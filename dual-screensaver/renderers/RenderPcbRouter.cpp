#include "ScreensaverRegistry.h"
#include "ScreenData.h"
#include "PixelCanvas.h"
#include "Clock.h"
#include "Random.h"
#include "settings/PcbSettings.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <queue>
#include <vector>

namespace {

constexpr int PCB_ID = 45;

struct GridPt {
    int x = 0;
    int y = 0;
};

enum class TracePhase : uint8_t {
    Routing = 0,
    Pulsing,
    Fading,
};

struct PcbTrace {
    std::vector<GridPt> pts;
    std::vector<float> cumLen;
    float totalLen = 0.0f;
    float progress = 0.0f; // 0..1 during Routing and Pulsing, 1..0 during Fading
    TracePhase phase = TracePhase::Routing;
    uint8_t colorIdx = 0;
};

struct PcbState {
    int frameW = 0;
    int frameH = 0;
    int gridW = 0;
    int gridH = 0;
    int cellPx = 8;
    std::vector<uint8_t> obstacles;
    std::vector<uint8_t> traceOcc;
    std::vector<GridPt> freeCells;
    std::vector<PcbTrace> traces;
    uint64_t lastTick = 0;
    float spawnCooldown = 0.0f;
    bool hadActive = false;

    // Reusable A* scratch buffers
    std::vector<int> gScore;
    std::vector<int> parent;
    std::vector<int8_t> inDir;
    std::vector<uint32_t> stamp;
    uint32_t searchId = 1;
};

inline uint32_t PremulARGB(uint8_t a, uint8_t r, uint8_t g, uint8_t b) {
    const uint32_t pa = a;
    const uint32_t pr = (static_cast<uint32_t>(r) * pa + 127) / 255;
    const uint32_t pg = (static_cast<uint32_t>(g) * pa + 127) / 255;
    const uint32_t pb = (static_cast<uint32_t>(b) * pa + 127) / 255;
    return (pa << 24) | (pr << 16) | (pg << 8) | pb;
}

inline void BlendPixel(uint32_t& dst, uint32_t srcPremul) {
    const uint32_t sa = srcPremul >> 24;
    if (sa == 0) return;
    if (sa == 255) {
        dst = srcPremul;
        return;
    }
    const uint32_t inv = 255 - sa;
    const uint32_t da = dst >> 24;
    const uint32_t dr = (dst >> 16) & 0xFF;
    const uint32_t dg = (dst >> 8) & 0xFF;
    const uint32_t db = dst & 0xFF;

    const uint32_t sr = (srcPremul >> 16) & 0xFF;
    const uint32_t sg = (srcPremul >> 8) & 0xFF;
    const uint32_t sb = srcPremul & 0xFF;

    const uint32_t oa = (std::min)(255u, sa + ((da * inv + 127) / 255));
    const uint32_t or_ = (std::min)(255u, sr + ((dr * inv + 127) / 255));
    const uint32_t og = (std::min)(255u, sg + ((dg * inv + 127) / 255));
    const uint32_t ob = (std::min)(255u, sb + ((db * inv + 127) / 255));
    dst = (oa << 24) | (or_ << 16) | (og << 8) | ob;
}

struct PaletteColors {
    uint8_t trR, trG, trB;
    uint8_t padR, padG, padB;
    uint8_t pulseR, pulseG, pulseB;
};

PaletteColors GetPalette(int mode, uint8_t idx) {
    if (mode == 3) {
        mode = idx % 3;
    }
    switch (mode) {
    case 1: // Cyber Cyan
        return { 40, 210, 235, 160, 245, 255, 230, 255, 255 };
    case 2: // Copper Amber
        return { 225, 135, 45, 255, 205, 95, 255, 245, 180 };
    default: // Classic PCB Emerald & Gold
        return { 45, 205, 115, 235, 195, 70, 210, 255, 225 };
    }
}

void DrawDisk(const Frame& f, int cx, int cy, int rOuter, int rInner, uint32_t col) {
    const int x0 = (std::max)(0, cx - rOuter);
    const int y0 = (std::max)(0, cy - rOuter);
    const int x1 = (std::min)(f.width - 1, cx + rOuter);
    const int y1 = (std::min)(f.height - 1, cy + rOuter);
    const int rOutSq = rOuter * rOuter;
    const int rInSq = rInner * rInner;
    for (int y = y0; y <= y1; ++y) {
        uint32_t* row = f.Row(y);
        const int dy = y - cy;
        for (int x = x0; x <= x1; ++x) {
            const int dx = x - cx;
            const int d2 = dx * dx + dy * dy;
            if (d2 <= rOutSq && d2 >= rInSq) {
                BlendPixel(row[x], col);
            }
        }
    }
}

void DrawThickSegment(const Frame& f, float x0, float y0, float x1, float y1, int radius, uint32_t col) {
    const float dx = x1 - x0;
    const float dy = y1 - y0;
    const float len = std::sqrt(dx * dx + dy * dy);
    const int steps = (std::max)(1, static_cast<int>(std::ceil(len)));
    const int rSq = radius * radius;
    for (int i = 0; i <= steps; ++i) {
        const float t = static_cast<float>(i) / static_cast<float>(steps);
        const int cx = static_cast<int>(std::lround(x0 + dx * t));
        const int cy = static_cast<int>(std::lround(y0 + dy * t));
        const int px0 = (std::max)(0, cx - radius);
        const int py0 = (std::max)(0, cy - radius);
        const int px1 = (std::min)(f.width - 1, cx + radius);
        const int py1 = (std::min)(f.height - 1, cy + radius);
        for (int py = py0; py <= py1; ++py) {
            uint32_t* row = f.Row(py);
            const int oy = py - cy;
            for (int px = px0; px <= px1; ++px) {
                const int ox = px - cx;
                if (ox * ox + oy * oy <= rSq) {
                    row[px] = col;
                }
            }
        }
    }
}

void BuildObstacleGrid(PcbState& s, const ScreenData* data, int w, int h) {
    s.frameW = w;
    s.frameH = h;
    s.cellPx = (std::max)(8, h / 135);
    s.gridW = (std::max)(16, w / s.cellPx);
    s.gridH = (std::max)(12, h / s.cellPx);
    const size_t total = static_cast<size_t>(s.gridW) * s.gridH;
    s.obstacles.assign(total, 0);
    s.traceOcc.assign(total, 0);
    s.gScore.assign(total, 0);
    s.parent.assign(total, -1);
    s.inDir.assign(total, -1);
    s.stamp.assign(total, 0);
    s.traces.clear();
    s.freeCells.clear();

    if (data && data->desktopGridW > 0 && data->desktopGridH > 0 &&
        data->desktopObstacles.size() == static_cast<size_t>(data->desktopGridW) * data->desktopGridH) {
        for (int gy = 0; gy < s.gridH; ++gy) {
            const int sy = (std::min)(data->desktopGridH - 1, (gy * data->desktopGridH) / s.gridH);
            for (int gx = 0; gx < s.gridW; ++gx) {
                const int sx = (std::min)(data->desktopGridW - 1, (gx * data->desktopGridW) / s.gridW);
                s.obstacles[static_cast<size_t>(gy) * s.gridW + gx] =
                    data->desktopObstacles[static_cast<size_t>(sy) * data->desktopGridW + sx];
            }
        }
    } else {
        // Fallback procedural obstacles (simulated windows/text/icons) for preview, golden, and headless runs.
        auto blockRect = [&](int rx, int ry, int rw, int rh) {
            const int x0 = (std::max)(0, rx);
            const int y0 = (std::max)(0, ry);
            const int x1 = (std::min)(s.gridW, rx + rw);
            const int y1 = (std::min)(s.gridH, ry + rh);
            for (int y = y0; y < y1; ++y) {
                for (int x = x0; x < x1; ++x) {
                    s.obstacles[static_cast<size_t>(y) * s.gridW + x] = 1;
                }
            }
        };
        blockRect(s.gridW / 6, s.gridH / 6, s.gridW / 3, s.gridH / 2);
        blockRect(s.gridW * 5 / 9, s.gridH / 4, s.gridW / 4, s.gridH / 3);
        blockRect(2, 2, s.gridW / 12, s.gridH * 2 / 3);
        blockRect(0, s.gridH - 4, s.gridW, 4);
    }

    // Keep a 1-cell border clear so edge-to-edge traces never clip off-screen.
    for (int gy = 1; gy < s.gridH - 1; ++gy) {
        for (int gx = 1; gx < s.gridW - 1; ++gx) {
            if (s.obstacles[static_cast<size_t>(gy) * s.gridW + gx] == 0) {
                s.freeCells.push_back({ gx, gy });
            }
        }
    }
}

void MarkTraceOccupancy(PcbState& s, const PcbTrace& tr, uint8_t val) {
    for (const GridPt& p : tr.pts) {
        if (p.x >= 0 && p.x < s.gridW && p.y >= 0 && p.y < s.gridH) {
            s.traceOcc[static_cast<size_t>(p.y) * s.gridW + p.x] = val;
        }
    }
}

bool TryRouteTrace(PcbState& s, PcbTrace& outTrace) {
    if (s.freeCells.size() < 2) return false;
    const int nFree = static_cast<int>(s.freeCells.size());
    const int startPick = Rand() % nFree;
    const GridPt start = s.freeCells[startPick];
    const size_t startIdx = static_cast<size_t>(start.y) * s.gridW + start.x;
    if (s.traceOcc[startIdx] != 0) return false;

    const int minDist = (std::max)(8, s.gridH / 10);
    const int maxDist = (std::max)(18, s.gridW / 3);
    GridPt goal = {};
    bool foundGoal = false;
    for (int tries = 0; tries < 10; ++tries) {
        const int candPick = Rand() % nFree;
        const GridPt cand = s.freeCells[candPick];
        const size_t candIdx = static_cast<size_t>(cand.y) * s.gridW + cand.x;
        if (s.traceOcc[candIdx] != 0) continue;
        const int dist = std::abs(cand.x - start.x) + std::abs(cand.y - start.y);
        if (dist >= minDist && dist <= maxDist) {
            goal = cand;
            foundGoal = true;
            break;
        }
    }
    if (!foundGoal) return false;

    const int gw = s.gridW;
    const int gh = s.gridH;
    const int goalIdx = goal.y * gw + goal.x;
    const uint32_t sid = ++s.searchId;

    static constexpr int kDx[8] = { 1, 1, 0, -1, -1, -1, 0, 1 };
    static constexpr int kDy[8] = { 0, 1, 1, 1, 0, -1, -1, -1 };
    static constexpr int kCost[8] = { 10, 14, 10, 14, 10, 14, 10, 14 };

    struct Node {
        int f;
        int idx;
        bool operator>(const Node& o) const { return f > o.f; }
    };

    auto heuristic = [&](int x, int y) -> int {
        const int dx = std::abs(goal.x - x);
        const int dy = std::abs(goal.y - y);
        const int mn = (std::min)(dx, dy);
        const int mx = (std::max)(dx, dy);
        return mn * 14 + (mx - mn) * 10;
    };

    std::priority_queue<Node, std::vector<Node>, std::greater<Node>> pq;
    const int sIdx = start.y * gw + start.x;
    s.stamp[sIdx] = sid;
    s.gScore[sIdx] = 0;
    s.parent[sIdx] = -1;
    s.inDir[sIdx] = -1;
    pq.push({ heuristic(start.x, start.y), sIdx });

    int expansions = 0;
    constexpr int kMaxExpansions = 550;
    bool reached = false;

    while (!pq.empty() && expansions < kMaxExpansions) {
        const Node cur = pq.top();
        pq.pop();
        if (cur.idx == goalIdx) {
            reached = true;
            break;
        }
        ++expansions;
        const int cx = cur.idx % gw;
        const int cy = cur.idx / gw;
        const int curG = s.gScore[cur.idx];
        const int prevDir = s.inDir[cur.idx];

        for (int d = 0; d < 8; ++d) {
            const int nx = cx + kDx[d];
            const int ny = cy + kDy[d];
            if (nx <= 0 || nx >= gw - 1 || ny <= 0 || ny >= gh - 1) continue;
            const int nIdx = ny * gw + nx;
            if (s.obstacles[nIdx] != 0 || s.traceOcc[nIdx] != 0) continue;

            // Prevent diagonal corner-cutting through two adjacent obstacles.
            if (kDx[d] != 0 && kDy[d] != 0) {
                const int adj1 = cy * gw + nx;
                const int adj2 = ny * gw + cx;
                if (s.obstacles[adj1] != 0 && s.obstacles[adj2] != 0) continue;
            }

            const int turnPenalty = (prevDir >= 0 && prevDir != d) ? 8 : 0;
            const int ng = curG + kCost[d] + turnPenalty;
            if (s.stamp[nIdx] != sid || ng < s.gScore[nIdx]) {
                s.stamp[nIdx] = sid;
                s.gScore[nIdx] = ng;
                s.parent[nIdx] = cur.idx;
                s.inDir[nIdx] = static_cast<int8_t>(d);
                pq.push({ ng + heuristic(nx, ny), nIdx });
            }
        }
    }

    if (!reached) return false;

    outTrace.pts.clear();
    for (int cur = goalIdx; cur != -1; cur = s.parent[cur]) {
        outTrace.pts.push_back({ cur % gw, cur / gw });
    }
    std::reverse(outTrace.pts.begin(), outTrace.pts.end());
    if (outTrace.pts.size() < 4) return false;

    outTrace.cumLen.resize(outTrace.pts.size());
    outTrace.cumLen[0] = 0.0f;
    for (size_t i = 1; i < outTrace.pts.size(); ++i) {
        const float dx = static_cast<float>(outTrace.pts[i].x - outTrace.pts[i - 1].x);
        const float dy = static_cast<float>(outTrace.pts[i].y - outTrace.pts[i - 1].y);
        outTrace.cumLen[i] = outTrace.cumLen[i - 1] + std::sqrt(dx * dx + dy * dy);
    }
    outTrace.totalLen = outTrace.cumLen.back();
    outTrace.phase = TracePhase::Routing;
    outTrace.progress = 0.0f;
    outTrace.colorIdx = static_cast<uint8_t>(Rand() % 6);
    MarkTraceOccupancy(s, outTrace, 1);
    return true;
}

GridPt CellCenter(const PcbState& s, const GridPt& p) {
    return { p.x * s.cellPx + s.cellPx / 2, p.y * s.cellPx + s.cellPx / 2 };
}

void DrawTrace(const Frame& f, const PcbState& s, const PcbTrace& tr, int paletteMode) {
    if (tr.pts.size() < 2 || tr.totalLen <= 0.0f) return;
    const PaletteColors pal = GetPalette(paletteMode, tr.colorIdx);

    const float fadeAlpha = (tr.phase == TracePhase::Fading) ? tr.progress : 1.0f;
    const uint8_t traceAlpha = static_cast<uint8_t>(std::clamp(165.0f * fadeAlpha, 0.0f, 255.0f));
    const uint8_t padAlpha = static_cast<uint8_t>(std::clamp(215.0f * fadeAlpha, 0.0f, 255.0f));
    if (traceAlpha == 0) return;

    const uint32_t traceCol = PremulARGB(traceAlpha, pal.trR, pal.trG, pal.trB);
    const uint32_t padCol = PremulARGB(padAlpha, pal.padR, pal.padG, pal.padB);
    const int traceRad = (std::max)(1, s.cellPx / 6);
    const int padOuter = (std::max)(3, s.cellPx / 2);
    const int padInner = (std::max)(1, padOuter / 2);

    const float drawDist = (tr.phase == TracePhase::Routing)
        ? tr.totalLen * tr.progress
        : tr.totalLen;

    // Start via pad
    const GridPt pStart = CellCenter(s, tr.pts.front());
    DrawDisk(f, pStart.x, pStart.y, padOuter, padInner, padCol);

    // Trace segments up to drawDist
    for (size_t i = 1; i < tr.pts.size(); ++i) {
        const float d0 = tr.cumLen[i - 1];
        if (d0 >= drawDist) break;
        const float d1 = tr.cumLen[i];
        const GridPt a = CellCenter(s, tr.pts[i - 1]);
        const GridPt b = CellCenter(s, tr.pts[i]);
        if (d1 <= drawDist) {
            DrawThickSegment(f, static_cast<float>(a.x), static_cast<float>(a.y),
                             static_cast<float>(b.x), static_cast<float>(b.y), traceRad, traceCol);
        } else {
            const float segT = (drawDist - d0) / (std::max)(0.001f, d1 - d0);
            const float ex = a.x + (b.x - a.x) * segT;
            const float ey = a.y + (b.y - a.y) * segT;
            DrawThickSegment(f, static_cast<float>(a.x), static_cast<float>(a.y), ex, ey, traceRad, traceCol);
            break;
        }
    }

    // End via pad (appears once routed)
    if (tr.phase != TracePhase::Routing) {
        const GridPt pEnd = CellCenter(s, tr.pts.back());
        DrawDisk(f, pEnd.x, pEnd.y, padOuter, padInner, padCol);
    }

    // Short bright signal pulse traveling along the completed trace
    if (tr.phase == TracePhase::Pulsing) {
        const float pulsePos = tr.totalLen * tr.progress;
        const float tailLen = (std::min)(5.0f, tr.totalLen * 0.25f);
        const float tailStart = (std::max)(0.0f, pulsePos - tailLen);
        const uint32_t pulseCol = PremulARGB(245, pal.pulseR, pal.pulseG, pal.pulseB);

        for (size_t i = 1; i < tr.pts.size(); ++i) {
            const float d0 = tr.cumLen[i - 1];
            const float d1 = tr.cumLen[i];
            if (d1 < tailStart) continue;
            if (d0 > pulsePos) break;
            const float segLen = (std::max)(0.001f, d1 - d0);
            const float t0 = (std::clamp)((tailStart - d0) / segLen, 0.0f, 1.0f);
            const float t1 = (std::clamp)((pulsePos - d0) / segLen, 0.0f, 1.0f);
            const GridPt a = CellCenter(s, tr.pts[i - 1]);
            const GridPt b = CellCenter(s, tr.pts[i]);
            DrawThickSegment(
                f,
                a.x + (b.x - a.x) * t0, a.y + (b.y - a.y) * t0,
                a.x + (b.x - a.x) * t1, a.y + (b.y - a.y) * t1,
                traceRad + 1, pulseCol);
        }
    }
}

} // namespace

void RenderPcbRouter(const Frame& frame, ScreenData* data) {
    if (frame.width <= 0 || frame.height <= 0 || !data) return;

    auto& s = data->GetCustomState<PcbState>(PCB_ID);
    const uint64_t now = NowMs();
    if (s.frameW != frame.width || s.frameH != frame.height) {
        BuildObstacleGrid(s, data, frame.width, frame.height);
        s.lastTick = now;
        s.spawnCooldown = 0.0f;
    }

    const float dt = static_cast<float>((std::min<uint64_t>)(now - s.lastTick, 200)) / 1000.0f;
    s.lastTick = now;

    const int maxTraces = std::clamp(g_PcbDensity, 4, 24);
    const float speed = static_cast<float>(std::clamp(g_PcbSpeed, 0.5, 3.0));

    s.spawnCooldown -= dt;
    if (static_cast<int>(s.traces.size()) < maxTraces && s.spawnCooldown <= 0.0f) {
        PcbTrace tr;
        if (TryRouteTrace(s, tr)) {
            s.traces.push_back(std::move(tr));
            s.spawnCooldown = 0.14f / speed;
        } else {
            s.spawnCooldown = 0.08f;
        }
    }

    for (size_t i = 0; i < s.traces.size();) {
        PcbTrace& tr = s.traces[i];
        if (tr.phase == TracePhase::Routing) {
            const float rate = (18.0f * speed) / (std::max)(4.0f, tr.totalLen);
            tr.progress += dt * rate;
            if (tr.progress >= 1.0f) {
                tr.progress = 0.0f;
                tr.phase = TracePhase::Pulsing;
            }
        } else if (tr.phase == TracePhase::Pulsing) {
            const float rate = (28.0f * speed) / (std::max)(4.0f, tr.totalLen);
            tr.progress += dt * rate;
            if (tr.progress >= 1.0f) {
                tr.progress = 1.0f;
                tr.phase = TracePhase::Fading;
            }
        } else {
            tr.progress -= dt * 0.9f * speed;
            if (tr.progress <= 0.0f) {
                MarkTraceOccupancy(s, tr, 0);
                s.traces.erase(s.traces.begin() + static_cast<ptrdiff_t>(i));
                continue;
            }
        }
        DrawTrace(frame, s, tr, g_PcbColorMode);
        ++i;
    }

    const bool active = !s.traces.empty();
    if (active || s.hadActive) {
        data->dirtyAll = true;
    }
    s.hadActive = active;
}

REGISTER_SCREENSAVER(
    PCB_ID,
    L"PCB Auto-Router",
    "pcb",
    { "pcb", "router", "circuit" },
    WRAP_FRAME(RenderPcbRouter),
    GetPcbSettings(),
    false,
    true
);
