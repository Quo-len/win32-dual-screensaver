#include "ScreensaverRegistry.h"
#include "ScreenData.h"
#include "Overlay.h"
#include "Clock.h"
#include "Random.h"
#include "settings/MeltSettings.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace {

constexpr int MELT_ID = 48;
constexpr int MAX_PATCHES = 10;
constexpr int MAX_STREAKS = 80;
constexpr int MAX_PATCH_PIXELS = 220000;
constexpr int MAX_TOTAL_PIXELS = 1200000;
constexpr float COPY_TIMEOUT_S = 1.5f;
constexpr float FADE_DURATION_S = 2.2f;

enum class PatchPhase : uint8_t {
    Inactive = 0,
    WaitingCopy,
    Melting,
    Holding,
    Fading
};

struct MeltCol {
    int x0 = 0;       // inclusive, monitor-local
    int x1 = 0;       // exclusive, monitor-local
    int maxDrop = 0;
    float delay = 0.0f;
    float duration = 2.0f;
    float fadeDelay = 0.0f;
    int curDrop = 0;
    int cachedAlpha = 255;
};

struct MeltStreak {
    int x = 0;
    int y = 0;
    float len = 0.0f;
    float maxLen = 0.0f;
    float vel = 0.0f;
    float fadeDelay = 0.0f;
    uint8_t r = 0;
    uint8_t g = 0;
    uint8_t b = 0;
    uint8_t baseAlpha = 200;
};

struct MeltPatch {
    PatchPhase phase = PatchPhase::Inactive;
    IRect src;              // captured desktop region
    IRect bounds;           // src unioned with max streak reach for OverlayDamage
    std::vector<MeltCol> cols;
    std::vector<uint32_t> px; // 0x00RRGGBB rows, size = srcW * srcH
    std::vector<MeltStreak> streaks;

    bool anchored = false;
    uint64_t anchorOwner = 0;
    int anchorTop = 0;

    float phaseTime = 0.0f;
    float holdDuration = 6.0f;
    float fadeProgress = 0.0f; // 0.0 = full, 1.0 = healed
    bool visualChanged = true;
};

struct MeltState {
    std::vector<MeltPatch> pool;
    OverlayDamage damage;
    uint64_t lastTick = 0;
    float spawnTimer = 0.0f;
    int lastPlatformsVersion = -1;
    int lastW = 0;
    int lastH = 0;
    bool initialized = false;
};

inline int RandRange(int lo, int hi) {
    if (hi <= lo) return lo;
    return lo + static_cast<int>(Rand() % static_cast<uint32_t>(hi - lo + 1));
}

inline float Rand01() {
    return static_cast<float>(Rand() & 0xFFFFu) / 65535.0f;
}

inline uint8_t ClampU8(int v) {
    return static_cast<uint8_t>(v < 0 ? 0 : (v > 255 ? 255 : v));
}

inline float SmoothStepFade(float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    return 1.0f - t * t * (3.0f - 2.0f * t);
}

inline uint32_t ScaleRgb(uint32_t rgb, int num, int den) {
    const int r = static_cast<int>((rgb >> 16) & 0xFFu) * num / den;
    const int g = static_cast<int>((rgb >> 8) & 0xFFu) * num / den;
    const int b = static_cast<int>(rgb & 0xFFu) * num / den;
    return (static_cast<uint32_t>(ClampU8(r)) << 16) |
           (static_cast<uint32_t>(ClampU8(g)) << 8) |
           static_cast<uint32_t>(ClampU8(b));
}

int TotalActivePixels(const MeltState& s) {
    int total = 0;
    for (const MeltPatch& p : s.pool) {
        if (p.phase != PatchPhase::Inactive) {
            total += (p.src.right - p.src.left) * (p.src.bottom - p.src.top);
        }
    }
    return total;
}

int ActivePatchCount(const MeltState& s) {
    int n = 0;
    for (const MeltPatch& p : s.pool) {
        if (p.phase != PatchPhase::Inactive) ++n;
    }
    return n;
}

// Synthesizes a crisp dark-slate window/terminal strip for preview, golden tests,
// benchmarks, and hosts without desktop copy support.
void SynthesizePatchPixels(MeltPatch& p) {
    const int w = p.src.right - p.src.left;
    const int h = p.src.bottom - p.src.top;
    if (w <= 0 || h <= 0) return;
    p.px.assign(static_cast<size_t>(w) * h, 0x00181C26u);

    const int titleH = (std::min)(h, (std::max)(18, h / 7));
    const uint32_t titleBg = 0x00262C3Au;
    const uint32_t borderCol = 0x00465068u;

    for (int y = 0; y < h; ++y) {
        uint32_t* row = p.px.data() + static_cast<size_t>(y) * w;
        const uint32_t bg = (y < titleH) ? titleBg : 0x00161922u;
        std::fill(row, row + w, bg);
        if (y == 0 || y == h - 1) {
            std::fill(row, row + w, borderCol);
        } else {
            row[0] = borderCol;
            row[w - 1] = borderCol;
        }
    }

    static constexpr uint32_t kDots[3] = { 0x00EB5F55u, 0x00F0BE4Bu, 0x0055C873u };
    const int dotY = titleH / 2;
    for (int d = 0; d < 3; ++d) {
        const int cx = 14 + d * 16;
        if (cx + 5 >= w) break;
        for (int dy = -4; dy <= 4; ++dy) {
            const int yy = dotY + dy;
            if (yy <= 0 || yy >= titleH) continue;
            for (int dx = -4; dx <= 4; ++dx) {
                if (dx * dx + dy * dy <= 14) {
                    p.px[static_cast<size_t>(yy) * w + (cx + dx)] = kDots[d];
                }
            }
        }
    }

    const int titleTextY = (std::max)(2, dotY - 2);
    const int titleBarEnd = (std::min)(w - 14, 68 + w / 3);
    for (int y = titleTextY; y < titleTextY + 4 && y < titleH - 1; ++y) {
        for (int x = 66; x < titleBarEnd; ++x) {
            if (((x - 66) % 9) < 7) {
                p.px[static_cast<size_t>(y) * w + x] = 0x00C8D2E4u;
            }
        }
    }

    static constexpr uint32_t kSyntax[6] = {
        0x00569CD6u, 0x004EC9B0u, 0x00CE9178u,
        0x00B5CEA8u, 0x00C586C0u, 0x00DCDCA8u
    };
    const int lineStep = 16;
    for (int ly = titleH + 10; ly + 5 < h - 4; ly += lineStep) {
        const int indent = 16 + RandRange(0, 3) * 16;
        const int segCount = RandRange(2, 6);
        int cx = indent;
        for (int seg = 0; seg < segCount && cx + 12 < w - 10; ++seg) {
            const int segLen = RandRange(16, 68);
            const uint32_t col = kSyntax[Rand() % 6];
            const int xEnd = (std::min)(w - 10, cx + segLen);
            for (int y = ly; y < ly + 4; ++y) {
                for (int x = cx; x < xEnd; ++x) {
                    p.px[static_cast<size_t>(y) * w + x] = col;
                }
            }
            cx = xEnd + 7;
        }
    }
}

int BuildStreaks(MeltPatch& p, int floorY) {
    p.streaks.clear();
    int maxReach = p.src.bottom;
    if (!g_MeltStreaks) return maxReach;

    const int srcW = p.src.right - p.src.left;
    const int srcH = p.src.bottom - p.src.top;
    if (srcW < 8 || srcH < 8 || p.px.empty()) return maxReach;

    const int maxSamples = 420;
    const int maxExtraBelow = (std::max)(20, (std::min)(95, floorY - p.src.bottom));
    for (int i = 0; i < maxSamples && static_cast<int>(p.streaks.size()) < MAX_STREAKS; ++i) {
        const int lx = RandRange(2, srcW - 3);
        const int ly = RandRange(4, srcH - 4);
        const uint32_t rgb = p.px[static_cast<size_t>(ly) * srcW + lx];
        const int r = static_cast<int>((rgb >> 16) & 0xFFu);
        const int g = static_cast<int>((rgb >> 8) & 0xFFu);
        const int b = static_cast<int>(rgb & 0xFFu);
        const int lum = (r * 3 + g * 6 + b) / 10;
        const int maxC = (std::max)(r, (std::max)(g, b));
        const int minC = (std::min)(r, (std::min)(g, b));
        if (lum < 120 && (maxC - minC) < 45) continue;

        const int worldX = p.src.left + lx;
        bool tooClose = false;
        for (const MeltStreak& existing : p.streaks) {
            if (std::abs(existing.x - worldX) < 3) {
                tooClose = true;
                break;
            }
        }
        if (tooClose) continue;

        MeltStreak st;
        st.x = worldX;
        st.y = p.src.top + ly;
        const int avail = (std::max)(12, floorY - st.y - 2);
        const int capLen = (std::min)(avail, (srcH - ly) + maxExtraBelow);
        st.maxLen = static_cast<float>(RandRange(24, (std::max)(26, capLen)));
        st.vel = 32.0f + Rand01() * 54.0f;
        st.fadeDelay = Rand01() * 0.30f;
        st.r = static_cast<uint8_t>(r);
        st.g = static_cast<uint8_t>(g);
        st.b = static_cast<uint8_t>(b);
        st.baseAlpha = static_cast<uint8_t>(RandRange(175, 225));
        maxReach = (std::max)(maxReach, st.y + static_cast<int>(st.maxLen) + 2);
        p.streaks.push_back(st);
    }
    return (std::min)(floorY, maxReach);
}

void BuildColumns(MeltPatch& p, int frameW, int floorY) {
    p.cols.clear();
    const int srcW = p.src.right - p.src.left;
    const int srcH = p.src.bottom - p.src.top;
    if (srcW <= 0 || srcH <= 16) return;

    const float colScale = static_cast<float>(g_MeltColumnWidth) / 4.0f;
    const float resScale = (std::max)(0.85f, static_cast<float>(frameW) / 1920.0f);
    const int minColW = (std::max)(2, static_cast<int>(std::lround(2.0f * colScale * resScale)));
    const int maxColW = (std::max)(minColW + 1, static_cast<int>(std::lround(6.0f * colScale * resScale)));

    int xCursor = p.src.left;
    while (xCursor < p.src.right) {
        const int cw = RandRange(minColW, maxColW);
        const int nextX = (std::min)(p.src.right, xCursor + cw);
        MeltCol col;
        col.x0 = xCursor;
        col.x1 = nextX;
        p.cols.push_back(col);
        xCursor = nextX;
    }

    const int colCount = static_cast<int>(p.cols.size());
    const int maxAllowedDrop = (std::max)(16, srcH - 12);
    float prevFactor = 0.45f;

    for (int i = 0; i < colCount; ++i) {
        MeltCol& col = p.cols[i];
        // ~22% of columns stay untouched so crisp desktop shows between drips
        if (Rand01() >= 0.78f) {
            col.maxDrop = 0;
            continue;
        }

        const float raw = 0.20f + 0.80f * std::pow(Rand01(), 1.35f);
        const float blended = prevFactor * 0.20f + raw * 0.80f;
        prevFactor = blended;

        // Soft taper only at the outer ~8% edges
        const float u = (static_cast<float>(i) + 0.5f) / static_cast<float>(colCount);
        float edgeTaper = 1.0f;
        if (u < 0.08f) {
            edgeTaper = 0.25f + 0.75f * (u / 0.08f);
        } else if (u > 0.92f) {
            edgeTaper = 0.25f + 0.75f * ((1.0f - u) / 0.08f);
        }

        const float frac = std::clamp(0.45f + 0.40f * blended, 0.20f, 0.85f) * edgeTaper;
        col.maxDrop = std::clamp(static_cast<int>(srcH * frac), 8, maxAllowedDrop);
        col.delay = Rand01() * 0.45f;
        col.duration = (1.6f + Rand01() * 1.8f) / (std::max)(0.25f, g_MeltSpeed);
        col.fadeDelay = Rand01() * 0.35f;
        col.curDrop = 0;
    }

    const int maxExtra = g_MeltStreaks ? (std::min)(95, (std::max)(0, floorY - p.src.bottom)) : 0;
    p.bounds = { p.src.left, p.src.top, p.src.right, (std::min)(floorY, p.src.bottom + maxExtra + 2) };
}

bool OverlapsActive(const MeltState& s, const IRect& candidate) {
    for (const MeltPatch& p : s.pool) {
        if (p.phase == PatchPhase::Inactive) continue;
        if (candidate.left < p.src.right + 16 && candidate.right > p.src.left - 16 &&
            candidate.top < p.src.bottom + 16 && candidate.bottom > p.src.top - 16) {
            return true;
        }
    }
    return false;
}

bool SpawnPatch(MeltState& s, ScreenData* data, int frameW, int frameH, bool prewarm, float prewarmTime) {
    const int floorY = data->FloorY(frameH, true);
    if (frameW < 96 || floorY < 96) return false;

    MeltPatch* slot = nullptr;
    for (MeltPatch& p : s.pool) {
        if (p.phase == PatchPhase::Inactive) {
            slot = &p;
            break;
        }
    }
    if (!slot) return false;

    const int margin = (std::max)(10, frameW / 64);
    const int minH = data->isPreview ? (std::max)(60, floorY / 3) : (std::max)(120, floorY / 5);
    const int maxH = data->isPreview ? (std::max)(minH + 20, floorY * 2 / 3) : (std::min)(280, (std::max)(minH + 40, floorY / 3));

    IRect chosen{};
    bool anchored = false;
    uint64_t anchorOwner = 0;
    int anchorTop = 0;

    std::vector<const DesktopPlatform*> platforms;
    for (const DesktopPlatform& dp : data->desktopPlatforms) {
        if (dp.owner == 0 && !dp.ledge) continue;
        if (dp.rect.right - dp.rect.left >= 120 && dp.rect.top >= margin && dp.rect.top < floorY - 80) {
            platforms.push_back(&dp);
        }
    }

    const bool tryAnchor = !platforms.empty() && (Rand() % 10 < 7);
    if (tryAnchor) {
        for (int attempt = 0; attempt < 6; ++attempt) {
            const DesktopPlatform* dp = platforms[Rand() % platforms.size()];
            const int pw = dp->rect.right - dp->rect.left;
            const int spanW = (std::min)(640, (std::max)(96, pw - 16));
            const int hMax = (std::min)(maxH, floorY - dp->rect.top - 12);
            const int hMin = (std::min)(minH, hMax);
            if (hMax < 64) continue;
            const int h = RandRange(hMin, hMax);
            const int xLo = (std::max)(margin, dp->rect.left + 8);
            const int xHi = (std::min)(frameW - margin - spanW, dp->rect.right - 8 - spanW);
            const int x = (xHi > xLo) ? RandRange(xLo, xHi) : xLo;
            const int w = (std::min)(spanW, frameW - margin - x);
            const int y = dp->rect.top;
            IRect cand = { x, y, x + w, y + h };
            if (w < 80 || (w * h) > MAX_PATCH_PIXELS) continue;
            if (!OverlapsActive(s, cand)) {
                chosen = cand;
                anchored = true;
                anchorOwner = dp->owner;
                anchorTop = dp->rect.top;
                break;
            }
        }
    }

    if (chosen.Empty()) {
        const int minW = data->isPreview ? (std::max)(120, frameW / 2) : (std::max)(220, frameW / 5);
        const int maxW = data->isPreview ? (std::max)(minW + 20, frameW * 3 / 4) : (std::min)(640, (std::max)(minW + 40, frameW * 2 / 5));
        for (int attempt = 0; attempt < 8; ++attempt) {
            const int w = RandRange(minW, (std::min)(maxW, frameW - margin * 2));
            const int hMax = (std::min)(maxH, floorY - margin - 12);
            if (hMax < 64) return false;
            const int h = RandRange((std::min)(minH, hMax), hMax);
            const int x = RandRange(margin, (std::max)(margin, frameW - margin - w));
            const int y = RandRange(margin, (std::max)(margin, floorY - h - 12));
            IRect cand = { x, y, x + w, y + h };
            if ((w * h) > MAX_PATCH_PIXELS) continue;
            if (!OverlapsActive(s, cand) || attempt == 7) {
                chosen = cand;
                break;
            }
        }
    }

    if (chosen.Empty()) return false;
    const int newPixels = (chosen.right - chosen.left) * (chosen.bottom - chosen.top);
    if (newPixels > MAX_PATCH_PIXELS || TotalActivePixels(s) + newPixels > MAX_TOTAL_PIXELS) {
        return false;
    }

    slot->src = chosen;
    slot->anchored = anchored;
    slot->anchorOwner = anchorOwner;
    slot->anchorTop = anchorTop;
    slot->phaseTime = 0.0f;
    const float holdJitter = 0.75f + Rand01() * 0.50f;
    slot->holdDuration = (std::max)(1.5f, g_MeltResetSec * holdJitter);
    slot->fadeProgress = 0.0f;
    slot->visualChanged = true;
    slot->streaks.clear();

    BuildColumns(*slot, frameW, floorY);

    if (data->canCopyDesktop) {
        slot->phase = PatchPhase::WaitingCopy;
        data->desktopCopyRequests.push_back(slot->src);
    } else {
        SynthesizePatchPixels(*slot);
        const int maxReach = BuildStreaks(*slot, floorY);
        slot->bounds.bottom = (std::max)(slot->bounds.bottom, maxReach);
        slot->phase = PatchPhase::Melting;
        if (prewarm) {
            slot->phaseTime = prewarmTime;
        }
    }
    return true;
}

void UpdatePlatformAnchors(MeltState& s, const ScreenData* data) {
    if (s.lastPlatformsVersion == data->desktopPlatformsVersion) return;
    s.lastPlatformsVersion = data->desktopPlatformsVersion;

    for (MeltPatch& p : s.pool) {
        if (p.phase == PatchPhase::Inactive || !p.anchored) continue;
        bool stillValid = false;
        for (const DesktopPlatform& dp : data->desktopPlatforms) {
            if (dp.owner == p.anchorOwner &&
                std::abs(dp.rect.top - p.anchorTop) <= 4 &&
                dp.rect.left < p.src.right && dp.rect.right > p.src.left) {
                stillValid = true;
                break;
            }
        }
        if (!stillValid) {
            if (p.phase == PatchPhase::WaitingCopy) {
                p.phase = PatchPhase::Inactive;
            } else if (p.phase == PatchPhase::Melting || p.phase == PatchPhase::Holding) {
                p.phase = PatchPhase::Fading;
                p.phaseTime = 0.0f;
                p.fadeProgress = 0.0f;
                p.visualChanged = true;
            }
        }
    }
}

void AdvancePatch(MeltPatch& p, float dt, int floorY) {
    if (p.phase == PatchPhase::Inactive) return;
    p.phaseTime += dt;

    if (p.phase == PatchPhase::WaitingCopy) {
        if (p.phaseTime >= COPY_TIMEOUT_S) {
            p.phase = PatchPhase::Inactive;
        }
        return;
    }

    if (p.phase == PatchPhase::Melting) {
        p.visualChanged = true;
        bool allDone = true;
        for (MeltCol& col : p.cols) {
            col.cachedAlpha = 255;
            if (col.maxDrop <= 0) continue;
            const float activeT = p.phaseTime - col.delay;
            if (activeT <= 0.0f) {
                col.curDrop = 0;
                allDone = false;
                continue;
            }
            const float u = std::clamp(activeT / col.duration, 0.0f, 1.0f);
            const float inv = 1.0f - u;
            const float eased = 1.0f - inv * inv * inv; // smooth cubic ease-out
            col.curDrop = static_cast<int>(std::lround(eased * static_cast<float>(col.maxDrop)));
            if (u < 1.0f) allDone = false;
        }

        for (MeltStreak& st : p.streaks) {
            const float nextLen = st.len + (st.vel * g_MeltSpeed) * dt;
            st.len = (std::min)(st.maxLen, nextLen);
            if (st.y + static_cast<int>(st.len) >= floorY) {
                st.len = static_cast<float>((std::max)(0, floorY - st.y - 1));
            }
        }

        if (allDone) {
            p.phase = PatchPhase::Holding;
            p.phaseTime = 0.0f;
        }
        return;
    }

    if (p.phase == PatchPhase::Holding) {
        bool streaksMoved = false;
        // Keep columns frozen at maxDrop and finish any remaining streaks
        for (MeltStreak& st : p.streaks) {
            if (st.len < st.maxLen) {
                const float prevLen = st.len;
                const float nextLen = st.len + (st.vel * g_MeltSpeed) * dt;
                st.len = (std::min)(st.maxLen, nextLen);
                if (st.y + static_cast<int>(st.len) >= floorY) {
                    st.len = static_cast<float>((std::max)(0, floorY - st.y - 1));
                }
                if (static_cast<int>(st.len) != static_cast<int>(prevLen)) {
                    streaksMoved = true;
                }
            }
        }
        p.visualChanged = streaksMoved;
        if (p.phaseTime >= p.holdDuration) {
            p.phase = PatchPhase::Fading;
            p.phaseTime = 0.0f;
            p.fadeProgress = 0.0f;
            p.visualChanged = true;
        }
        return;
    }

    if (p.phase == PatchPhase::Fading) {
        p.visualChanged = true;
        p.fadeProgress = std::clamp(p.phaseTime / FADE_DURATION_S, 0.0f, 1.0f);
        for (MeltCol& col : p.cols) {
            const float localT = (p.fadeProgress - col.fadeDelay) / (1.0f - 0.35f);
            col.cachedAlpha = static_cast<int>(std::lround(SmoothStepFade(localT) * 255.0f));
        }
        if (p.fadeProgress >= 1.0f) {
            p.phase = PatchPhase::Inactive;
        }
    }
}

void DrawPatch(const Frame& frame, const MeltPatch& p, const IRect& clip) {
    if (p.phase == PatchPhase::Inactive || p.phase == PatchPhase::WaitingCopy || p.px.empty()) return;

    const IRect hit = IntersectRects(p.bounds, clip);
    if (hit.Empty()) return;

    const int srcW = p.src.right - p.src.left;
    const int srcH = p.src.bottom - p.src.top;
    const int yStart = (std::max)(hit.top, p.src.top);
    const int yEnd = (std::min)(hit.bottom, p.src.bottom);
    const bool fading = (p.phase == PatchPhase::Fading);

    // Row-by-row drawing clamped strictly inside [src.top, src.bottom) and clip
    for (int y = yStart; y < yEnd; ++y) {
        const int localY = y - p.src.top;
        const int distFromBottom = srcH - 1 - localY;
        const int bottomFeather = (distFromBottom < 18) ? ((distFromBottom + 1) * 255 / 18) : 255;

        uint32_t* dstRow = frame.Row(y);

        for (const MeltCol& col : p.cols) {
            const int drop = col.curDrop;
            if (drop <= 0) continue;

            const int colAlphaScale = col.cachedAlpha;
            if (colAlphaScale <= 0) continue;

            const int cx0 = (std::max)(hit.left, col.x0);
            const int cx1 = (std::min)(hit.right, col.x1);
            if (cx0 >= cx1) continue;

            if (localY < drop) {
                if (g_MeltStyle == MELT_STYLE_DRIPS) {
                    const int topFeather = (localY < 5) ? ((localY + 1) * 255 / 5) : 255;
                    const int finalAlpha = (topFeather * colAlphaScale) / 255;
                    if (finalAlpha <= 0) continue;

                    const int distY = (std::min)(srcH - 1, (localY * 3) / 5);
                    const int smearY = (std::max)(0, distY - 6);
                    const int stretchY = (localY * (std::min)(srcH - 1, 20)) / (std::max)(1, drop);
                    static constexpr int kRipple[4] = { -1, 0, 1, 0 };
                    const int ripple = kRipple[((localY >> 2) + (col.x0 >> 1)) & 3];

                    const int distToDrop = drop - localY;
                    const int shade = (distToDrop <= 10)
                        ? (110 + (distToDrop - 1) * 105 / 9)
                        : 215;

                    const uint32_t* row1 = p.px.data() + static_cast<size_t>(distY) * srcW;
                    const uint32_t* row2 = p.px.data() + static_cast<size_t>(smearY) * srcW;
                    const uint32_t* row3 = p.px.data() + static_cast<size_t>(stretchY) * srcW;

                    if (finalAlpha == 255) {
                        for (int x = cx0; x < cx1; ++x) {
                            const int sx = std::clamp((x - p.src.left) + ripple, 0, srcW - 1);
                            const uint32_t c1 = row1[sx];
                            const uint32_t c2 = row2[sx];
                            const uint32_t c3 = row3[sx];

                            const uint32_t r = (2u * ((c1 >> 16) & 0xFFu) + ((c2 >> 16) & 0xFFu) + ((c3 >> 16) & 0xFFu)) >> 2;
                            const uint32_t g = (2u * ((c1 >> 8) & 0xFFu) + ((c2 >> 8) & 0xFFu) + ((c3 >> 8) & 0xFFu)) >> 2;
                            const uint32_t b = (2u * (c1 & 0xFFu) + (c2 & 0xFFu) + (c3 & 0xFFu)) >> 2;

                            const uint8_t sr = static_cast<uint8_t>((r * static_cast<uint32_t>(shade)) >> 8);
                            const uint8_t sg = static_cast<uint8_t>((g * static_cast<uint32_t>(shade)) >> 8);
                            const uint8_t sb = static_cast<uint8_t>((b * static_cast<uint32_t>(shade)) >> 8);
                            dstRow[x] = 0xFF000000u | (static_cast<uint32_t>(sr) << 16) | (static_cast<uint32_t>(sg) << 8) | sb;
                        }
                    } else {
                        for (int x = cx0; x < cx1; ++x) {
                            const int sx = std::clamp((x - p.src.left) + ripple, 0, srcW - 1);
                            const uint32_t c1 = row1[sx];
                            const uint32_t c2 = row2[sx];
                            const uint32_t c3 = row3[sx];

                            const uint32_t r = (2u * ((c1 >> 16) & 0xFFu) + ((c2 >> 16) & 0xFFu) + ((c3 >> 16) & 0xFFu)) >> 2;
                            const uint32_t g = (2u * ((c1 >> 8) & 0xFFu) + ((c2 >> 8) & 0xFFu) + ((c3 >> 8) & 0xFFu)) >> 2;
                            const uint32_t b = (2u * (c1 & 0xFFu) + (c2 & 0xFFu) + (c3 & 0xFFu)) >> 2;

                            const uint8_t sr = static_cast<uint8_t>((r * static_cast<uint32_t>(shade)) >> 8);
                            const uint8_t sg = static_cast<uint8_t>((g * static_cast<uint32_t>(shade)) >> 8);
                            const uint8_t sb = static_cast<uint8_t>((b * static_cast<uint32_t>(shade)) >> 8);
                            BlendPremul(dstRow[x], PremulARGB(static_cast<uint8_t>(finalAlpha), sr, sg, sb));
                        }
                    }
                } else if (g_MeltStyle == MELT_STYLE_VOID) {
                    int gapAlpha = (localY < 4) ? (70 + localY * 45) : 235;
                    gapAlpha = (gapAlpha * colAlphaScale) / 255;
                    if (gapAlpha <= 0) continue;
                    for (int x = cx0; x < cx1; ++x) {
                        const int sub = x % 3;
                        const uint8_t r = (sub == 0) ? 14 : 7;
                        const uint8_t g = (sub == 1) ? 15 : 9;
                        const uint8_t b = (sub == 2) ? 19 : 13;
                        BlendPremul(dstRow[x], PremulARGB(static_cast<uint8_t>(gapAlpha), r, g, b));
                    }
                } else {
                    // Wax Smear
                    int gapAlpha = (localY < 4) ? (70 + localY * 45) : 230;
                    gapAlpha = (gapAlpha * colAlphaScale) / 255;
                    if (gapAlpha <= 0) continue;
                    for (int x = cx0; x < cx1; ++x) {
                        const int localX = x - p.src.left;
                        const uint32_t topPx = p.px[static_cast<size_t>(localX)];
                        const int shade = 145 - (std::min)(55, localY * 45 / (std::max)(1, drop));
                        const uint32_t rgb = ScaleRgb(topPx, shade, 255);
                        BlendPremul(dstRow[x], PremulARGB(
                            static_cast<uint8_t>(gapAlpha),
                            static_cast<uint8_t>((rgb >> 16) & 0xFFu),
                            static_cast<uint8_t>((rgb >> 8) & 0xFFu),
                            static_cast<uint8_t>(rgb & 0xFFu)));
                    }
                }
            } else {
                const int srcY = localY - drop;
                if (srcY < 0 || srcY >= srcH) continue;
                const uint32_t* srcRow = p.px.data() + static_cast<size_t>(srcY) * srcW;
                const int pixAlpha = (colAlphaScale * bottomFeather) / 255;
                if (pixAlpha <= 0) continue;

                if (pixAlpha == 255) {
                    for (int x = cx0; x < cx1; ++x) {
                        const int localX = x - p.src.left;
                        dstRow[x] = 0xFF000000u | (srcRow[localX] & 0x00FFFFFFu);
                    }
                } else {
                    for (int x = cx0; x < cx1; ++x) {
                        const int localX = x - p.src.left;
                        const uint32_t rgb = srcRow[localX];
                        const uint32_t premul = PremulARGB(
                            static_cast<uint8_t>(pixAlpha),
                            static_cast<uint8_t>((rgb >> 16) & 0xFFu),
                            static_cast<uint8_t>((rgb >> 8) & 0xFFu),
                            static_cast<uint8_t>(rgb & 0xFFu));
                        BlendPremul(dstRow[x], premul);
                    }
                }
            }
        }
    }

    // Crisp 1 px pixel-sorting streaks
    if (g_MeltStreaks) {
        for (const MeltStreak& st : p.streaks) {
            const int len = static_cast<int>(st.len);
            if (len <= 0 || st.x < hit.left || st.x >= hit.right) continue;

            float stFade = 1.0f;
            if (fading) {
                const float localT = (p.fadeProgress - st.fadeDelay) / (1.0f - 0.30f);
                stFade = SmoothStepFade(localT);
            }
            const int stAlphaScale = static_cast<int>(std::lround(stFade * 255.0f));
            if (stAlphaScale <= 0) continue;

            const int kStart = (std::max)(0, hit.top - st.y);
            const int kEnd = (std::min)(len, hit.bottom - 1 - st.y);
            for (int k = kStart; k <= kEnd; ++k) {
                const int yy = st.y + k;
                const float t = static_cast<float>(k) / static_cast<float>(len + 1);
                const float tailFade = 1.0f - t;
                const int a = (static_cast<int>(st.baseAlpha * tailFade) * stAlphaScale) / 255;
                if (a <= 0) continue;

                const uint32_t premul = PremulARGB(static_cast<uint8_t>(a), st.r, st.g, st.b);
                BlendPremul(frame.Row(yy)[st.x], premul);
            }
        }
    }
}

} // namespace

void RenderMelt(const Frame& frame, ScreenData* data) {
    if (!data || frame.width <= 0 || frame.height <= 0) return;

    auto& s = data->GetCustomState<MeltState>(MELT_ID);
    const uint64_t now = NowMs();

    if (s.lastW != frame.width || s.lastH != frame.height) {
        s.lastW = frame.width;
        s.lastH = frame.height;
        s.pool.assign(MAX_PATCHES, MeltPatch{});
        s.lastTick = now;
        s.spawnTimer = 0.0f;
        s.initialized = false;
        s.lastPlatformsVersion = data->desktopPlatformsVersion;
    }

    const float dt = static_cast<float>((std::min)(now - s.lastTick, static_cast<uint64_t>(100))) / 1000.0f;
    s.lastTick = now;

    const int floorY = data->FloorY(frame.height, true);

    if (!data->desktopCopies.empty()) {
        for (MeltPatch& p : s.pool) {
            if (p.phase != PatchPhase::WaitingCopy) continue;
            const size_t expected = static_cast<size_t>(p.src.right - p.src.left) * (p.src.bottom - p.src.top);
            for (ScreenData::DesktopCopy& copy : data->desktopCopies) {
                if (copy.rect == p.src && copy.px.size() == expected) {
                    p.px = std::move(copy.px);
                    const int maxReach = BuildStreaks(p, floorY);
                    p.bounds.bottom = (std::max)(p.bounds.bottom, maxReach);
                    p.phase = PatchPhase::Melting;
                    p.phaseTime = 0.0f;
                    p.visualChanged = true;
                    break;
                }
            }
        }
        data->desktopCopies.clear();
    }

    UpdatePlatformAnchors(s, data);

    const int targetCount = std::clamp(g_MeltDensity, 2, MAX_PATCHES);
    if (!s.initialized) {
        s.initialized = true;
        const int initial = (std::min)(2, targetCount);
        for (int i = 0; i < initial; ++i) {
            const float warm = (!data->canCopyDesktop) ? (i == 0 ? 0.65f : 0.30f) : 0.0f;
            SpawnPatch(s, data, frame.width, frame.height, !data->canCopyDesktop, warm);
        }
        s.spawnTimer = 0.7f;
    }

    s.spawnTimer -= dt;
    if (s.spawnTimer <= 0.0f) {
        if (ActivePatchCount(s) < targetCount) {
            SpawnPatch(s, data, frame.width, frame.height, false, 0.0f);
        }
        s.spawnTimer = 0.55f + Rand01() * 0.65f;
    }

    for (MeltPatch& p : s.pool) {
        AdvancePatch(p, dt, floorY);
        if (p.visualChanged) {
            if (p.phase != PatchPhase::WaitingCopy) {
                s.damage.Add(p.bounds);
            }
            p.visualChanged = false;
        }
    }

    s.damage.Begin(frame, *data);

    if (data->dirtyAll) {
        const IRect full = frame.Bounds();
        for (const MeltPatch& p : s.pool) {
            DrawPatch(frame, p, full);
        }
    } else {
        for (const IRect& r : data->dirtyRects) {
            for (const MeltPatch& p : s.pool) {
                DrawPatch(frame, p, r);
            }
        }
    }
}

REGISTER_SCREENSAVER(
    MELT_ID,
    L"Melting Screen",
    "melt",
    { "drip", "melting", "dripping" },
    WRAP_FRAME(RenderMelt),
    GetMeltSettings(),
    true,
    true
);
