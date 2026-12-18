#include "ScreensaverRegistry.h"
#include "ScreenData.h"
#include "Overlay.h"
#include "Clock.h"
#include "Random.h"
#include "settings/FifteenSettings.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <queue>
#include <unordered_map>
#include <vector>

namespace {

constexpr int FIFTEEN_ID = 50;
constexpr int MAX_BOARDS = 8;
constexpr float COPY_TIMEOUT_S = 1.5f;
constexpr float FADE_IN_S = 0.55f;
constexpr float FADE_OUT_S = 0.85f;
constexpr float PAUSE_SOLVE_S = 0.55f;

enum class PuzzlePhase : uint8_t {
    Inactive = 0,
    IdleDelay,
    WaitingCopy,
    FadeIn,
    Shuffling,
    PauseBeforeSolve,
    Solving,
    FadeOut
};

struct PuzzleBoard {
    PuzzlePhase phase = PuzzlePhase::Inactive;
    bool fullScreen = true;
    int n = 4;                  // 3 or 4
    int tileW = 80;
    int tileH = 80;
    int boardW = 320;           // n * tileW
    int boardH = 320;           // n * tileH
    IRect rect;                 // exact captured rectangle
    IRect outerBounds;          // rect padded by 6 px for bezel/shadow
    IRect lastRect;             // avoid repeating exact same spot immediately

    std::array<uint8_t, 36> tiles{}; // 0..n*n-2 live tiles, n*n-1 = empty slot
    int emptySlot = 15;
    std::vector<uint32_t> px;   // boardW * boardH, 0x00RRGGBB

    bool sliding = false;
    int slideFrom = 0;
    int slideTo = 0;
    uint8_t slideTile = 0;
    float slideT = 0.0f;

    std::vector<uint8_t> shuffleMoves;
    std::vector<uint8_t> solveMoves;
    size_t moveIdx = 0;

    bool anchored = false;
    uint64_t anchorOwner = 0;
    int anchorTop = 0;
    int anchorLeft = 0;

    float phaseTime = 0.0f;
    float idleDelay = 0.0f;
    bool needFullDamage = true;
};

struct FifteenState {
    std::vector<PuzzleBoard> boards;
    OverlayDamage damage;
    uint64_t lastTick = 0;
    int lastW = 0;
    int lastH = 0;
    int lastMode = -1;
    int lastGrid = -1;
    float lastSize = -1.0f;
    bool lastShowNumbers = false;
    int lastGapStyle = -1;
    int lastPlatformsVersion = -1;
    int mixCounter = 0;
    bool initialized = false;
};

inline int RandRange(int lo, int hi) {
    if (hi <= lo) return lo;
    return lo + static_cast<int>(Rand() % static_cast<uint32_t>(hi - lo + 1));
}

inline float SmoothStep(float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

inline uint8_t ClampU8(int v) {
    return static_cast<uint8_t>(v < 0 ? 0 : (v > 255 ? 255 : v));
}

inline uint32_t AdjustBrightness(uint32_t rgb, int delta) {
    const int r = static_cast<int>((rgb >> 16) & 0xFFu) + delta;
    const int g = static_cast<int>((rgb >> 8) & 0xFFu) + delta;
    const int b = static_cast<int>(rgb & 0xFFu) + delta;
    return (static_cast<uint32_t>(ClampU8(r)) << 16) |
           (static_cast<uint32_t>(ClampU8(g)) << 8) |
           static_cast<uint32_t>(ClampU8(b));
}

static constexpr uint8_t kDigitFont[10][5] = {
    { 0b111, 0b101, 0b101, 0b101, 0b111 },
    { 0b010, 0b110, 0b010, 0b010, 0b111 },
    { 0b111, 0b001, 0b111, 0b100, 0b111 },
    { 0b111, 0b001, 0b111, 0b001, 0b111 },
    { 0b101, 0b101, 0b111, 0b001, 0b001 },
    { 0b111, 0b100, 0b111, 0b001, 0b111 },
    { 0b111, 0b100, 0b111, 0b101, 0b111 },
    { 0b111, 0b001, 0b001, 0b010, 0b010 },
    { 0b111, 0b101, 0b111, 0b101, 0b111 },
    { 0b111, 0b101, 0b111, 0b001, 0b111 },
};

void DrawDigit3x5(const Frame& f, int ox, int oy, int digit, uint8_t a) {
    if (digit < 0 || digit > 9 || a == 0) return;
    const uint32_t fg = PremulARGB(a, 240, 246, 255);
    for (int r = 0; r < 5; ++r) {
        const int py = oy + r;
        if (py < 0 || py >= f.height) continue;
        const uint8_t bits = kDigitFont[digit][r];
        uint32_t* row = f.Row(py);
        for (int c = 0; c < 3; ++c) {
            if (bits & (1u << (2 - c))) {
                const int px = ox + c;
                if (px >= 0 && px < f.width) {
                    BlendPremul(row[px], fg);
                }
            }
        }
    }
}

void DrawTileNumber(const Frame& f, const IRect& clip, int tileLeft, int tileTop, int num, int alphaScale) {
    if (alphaScale <= 0 || num <= 0) return;
    const bool twoDigits = (num >= 10);
    const int pillW = twoDigits ? 11 : 7;
    const int pillH = 9;
    const int px0 = tileLeft + 4;
    const int py0 = tileTop + 4;
    const IRect pill = IntersectRects({ px0, py0, px0 + pillW, py0 + pillH }, clip);
    if (pill.Empty()) return;

    const uint32_t bg = PremulARGB(static_cast<uint8_t>((165 * alphaScale) / 255), 14, 18, 26);
    for (int y = pill.top; y < pill.bottom; ++y) {
        uint32_t* row = f.Row(y);
        for (int x = pill.left; x < pill.right; ++x) {
            BlendPremul(row[x], bg);
        }
    }

    const uint8_t fgA = static_cast<uint8_t>((235 * alphaScale) / 255);
    if (twoDigits) {
        DrawDigit3x5(f, px0 + 2, py0 + 2, num / 10, fgA);
        DrawDigit3x5(f, px0 + 6, py0 + 2, num % 10, fgA);
    } else {
        DrawDigit3x5(f, px0 + 2, py0 + 2, num, fgA);
    }
}

// Synthetic colorful IDE/gradient card (rectangular W x H) for preview, golden, and non-Win32 hosts
void SynthesizeBoardPixels(PuzzleBoard& b) {
    const int W = b.boardW;
    const int H = b.boardH;
    b.px.assign(static_cast<size_t>(W) * H, 0x00181C26u);

    const int titleH = (std::max)(18, H / 12);
    for (int y = 0; y < H; ++y) {
        uint32_t* row = b.px.data() + static_cast<size_t>(y) * W;
        if (y < titleH) {
            std::fill(row, row + W, 0x00262D3Du);
        } else {
            const uint8_t r = static_cast<uint8_t>(20 + (y * 16) / H);
            const uint8_t g = static_cast<uint8_t>(24 + (y * 22) / H);
            const uint8_t bl = static_cast<uint8_t>(36 + (y * 28) / H);
            std::fill(row, row + W, (static_cast<uint32_t>(r) << 16) | (static_cast<uint32_t>(g) << 8) | bl);
        }
        row[0] = 0x004A5670u;
        row[W - 1] = 0x004A5670u;
    }
    std::fill(b.px.begin(), b.px.begin() + W, 0x004A5670u);
    std::fill(b.px.begin() + static_cast<size_t>(H - 1) * W, b.px.end(), 0x004A5670u);

    static constexpr uint32_t kDots[3] = { 0x00EB5F55u, 0x00F0BE4Bu, 0x0055C873u };
    const int dotY = titleH / 2;
    for (int d = 0; d < 3; ++d) {
        const int cx = 14 + d * 15;
        for (int dy = -4; dy <= 4; ++dy) {
            const int yy = dotY + dy;
            if (yy <= 0 || yy >= titleH) continue;
            for (int dx = -4; dx <= 4; ++dx) {
                if (dx * dx + dy * dy <= 14 && cx + dx < W) {
                    b.px[static_cast<size_t>(yy) * W + (cx + dx)] = kDots[d];
                }
            }
        }
    }

    static constexpr uint32_t kSyntax[6] = {
        0x00569CD6u, 0x004EC9B0u, 0x00CE9178u,
        0x00B5CEA8u, 0x00C586C0u, 0x00F2C964u
    };
    const int lineStep = (std::max)(12, H / 20);
    for (int ly = titleH + 10; ly + 6 < H - 10; ly += lineStep) {
        const int indent = 12 + RandRange(0, 4) * 16;
        const int segCount = RandRange(2, 6);
        int cx = indent;
        for (int seg = 0; seg < segCount && cx + 14 < W - 10; ++seg) {
            const int segLen = RandRange(18, (std::max)(22, W / 7));
            const uint32_t col = kSyntax[Rand() % 6];
            const int xEnd = (std::min)(W - 10, cx + segLen);
            for (int y = ly; y < ly + 5; ++y) {
                for (int x = cx; x < xEnd; ++x) {
                    b.px[static_cast<size_t>(y) * W + x] = col;
                }
            }
            cx = xEnd + 8;
        }
    }

    const int badgeW = W / 6;
    const int badgeH = H / 6;
    for (int y = H - badgeH - 10; y < H - 10; ++y) {
        for (int x = W - badgeW - 10; x < W - 10; ++x) {
            if (x > 0 && y > titleH) {
                b.px[static_cast<size_t>(y) * W + x] = 0x004CA8F0u;
            }
        }
    }
}

uint64_t PackBoard(const std::array<uint8_t, 36>& tiles, int count) {
    uint64_t code = 0;
    for (int i = 0; i < count; ++i) {
        code |= static_cast<uint64_t>(tiles[i] & 0xFu) << (i * 4);
    }
    return code;
}

int ManhattanHeuristic(const std::array<uint8_t, 36>& tiles, int n) {
    const int emptyVal = n * n - 1;
    int dist = 0;
    for (int i = 0; i < n * n; ++i) {
        const int val = tiles[i];
        if (val == emptyVal) continue;
        const int curR = i / n;
        const int curC = i % n;
        const int dstR = val / n;
        const int dstC = val % n;
        dist += std::abs(curR - dstR) + std::abs(curC - dstC);
    }
    return dist;
}

void BuildSolveMoves(PuzzleBoard& b) {
    b.solveMoves.clear();
    const int n = b.n;
    const int count = n * n;
    const int emptyVal = count - 1;

    if (n <= 4) {
        std::array<uint8_t, 36> goal{};
        for (int i = 0; i < count; ++i) goal[i] = static_cast<uint8_t>(i);
        const uint64_t goalCode = PackBoard(goal, count);
        const uint64_t startCode = PackBoard(b.tiles, count);
        if (startCode == goalCode) return;

        struct Node {
            int f = 0;
            int g = 0;
            uint64_t code = 0;
            uint8_t emptyPos = 0;
        };
        struct Cmp {
            bool operator()(const Node& a, const Node& b) const { return a.f > b.f; }
        };

        const int weightNum = (n == 3) ? 10 : 18;
        constexpr int MAX_EXPANDED = 4500;

        std::priority_queue<Node, std::vector<Node>, Cmp> pq;
        std::unordered_map<uint64_t, int> bestG;
        std::unordered_map<uint64_t, std::pair<uint64_t, uint8_t>> parent;
        bestG.reserve(MAX_EXPANDED * 2);
        parent.reserve(MAX_EXPANDED * 2);

        const int h0 = ManhattanHeuristic(b.tiles, n);
        pq.push({ (h0 * weightNum) / 10, 0, startCode, static_cast<uint8_t>(b.emptySlot) });
        bestG[startCode] = 0;

        int expanded = 0;
        bool solved = false;
        static constexpr int kDr[4] = { -1, 1, 0, 0 };
        static constexpr int kDc[4] = { 0, 0, -1, 1 };

        while (!pq.empty() && expanded < MAX_EXPANDED) {
            const Node cur = pq.top();
            pq.pop();
            if (cur.code == goalCode) {
                solved = true;
                break;
            }
            auto itG = bestG.find(cur.code);
            if (itG != bestG.end() && cur.g > itG->second) continue;
            ++expanded;

            std::array<uint8_t, 36> state{};
            for (int i = 0; i < count; ++i) {
                state[i] = static_cast<uint8_t>((cur.code >> (i * 4)) & 0xFu);
            }

            const int er = cur.emptyPos / n;
            const int ec = cur.emptyPos % n;
            for (int d = 0; d < 4; ++d) {
                const int nr = er + kDr[d];
                const int nc = ec + kDc[d];
                if (nr < 0 || nr >= n || nc < 0 || nc >= n) continue;
                const int nextPos = nr * n + nc;

                std::array<uint8_t, 36> nxt = state;
                std::swap(nxt[cur.emptyPos], nxt[nextPos]);
                const uint64_t nxtCode = PackBoard(nxt, count);
                const int ng = cur.g + 1;

                auto it = bestG.find(nxtCode);
                if (it == bestG.end() || ng < it->second) {
                    bestG[nxtCode] = ng;
                    parent[nxtCode] = { cur.code, static_cast<uint8_t>(nextPos) };
                    const int h = ManhattanHeuristic(nxt, n);
                    pq.push({ ng + (h * weightNum) / 10, ng, nxtCode, static_cast<uint8_t>(nextPos) });
                }
            }
        }

        if (solved) {
            uint64_t cur = goalCode;
            while (cur != startCode) {
                auto it = parent.find(cur);
                if (it == parent.end()) break;
                b.solveMoves.push_back(it->second.second);
                cur = it->second.first;
            }
            std::reverse(b.solveMoves.begin(), b.solveMoves.end());
            return;
        }
    }

    int curEmpty = b.emptySlot;
    std::vector<uint8_t> rev;
    rev.reserve(b.shuffleMoves.size());
    std::vector<int> trace;
    trace.reserve(b.shuffleMoves.size() + 1);
    trace.push_back(emptyVal);
    for (uint8_t m : b.shuffleMoves) trace.push_back(static_cast<int>(m));

    for (int i = static_cast<int>(trace.size()) - 2; i >= 0; --i) {
        const uint8_t target = static_cast<uint8_t>(trace[i]);
        if (!rev.empty() && static_cast<int>(rev.back()) == curEmpty) {
            rev.pop_back();
        } else {
            rev.push_back(target);
        }
        curEmpty = target;
    }
    b.solveMoves = std::move(rev);
}

void GenerateShuffleMoves(PuzzleBoard& b) {
    b.shuffleMoves.clear();
    const int n = b.n;
    const int count = n * n;
    const int numMoves = (n == 3) ? RandRange(18, 26)
        : ((n == 4) ? RandRange(26, 38)
        : ((n == 5) ? RandRange(38, 56) : RandRange(52, 76)));

    int curEmpty = count - 1;
    int prevEmpty = -1;
    static constexpr int kDr[4] = { -1, 1, 0, 0 };
    static constexpr int kDc[4] = { 0, 0, -1, 1 };

    for (int m = 0; m < numMoves; ++m) {
        const int er = curEmpty / n;
        const int ec = curEmpty % n;
        int cands[4];
        int candCount = 0;
        for (int d = 0; d < 4; ++d) {
            const int nr = er + kDr[d];
            const int nc = ec + kDc[d];
            if (nr < 0 || nr >= n || nc < 0 || nc >= n) continue;
            const int idx = nr * n + nc;
            if (idx == prevEmpty) continue;
            cands[candCount++] = idx;
        }
        const int chosen = cands[Rand() % candCount];
        b.shuffleMoves.push_back(static_cast<uint8_t>(chosen));
        prevEmpty = curEmpty;
        curEmpty = chosen;
    }
}

bool OverlapsBoard(const FifteenState& s, const PuzzleBoard* self, const IRect& cand) {
    for (const PuzzleBoard& other : s.boards) {
        if (&other == self || other.phase == PuzzlePhase::Inactive || other.phase == PuzzlePhase::IdleDelay) continue;
        if (cand.left < other.rect.right + 12 && cand.right > other.rect.left - 12 &&
            cand.top < other.rect.bottom + 12 && cand.bottom > other.rect.top - 12) {
            return true;
        }
    }
    return false;
}

bool SpawnBoard(PuzzleBoard& b, FifteenState& s, ScreenData* data, int frameW, int frameH, bool prewarm) {
    const int floorY = data->FloorY(frameH, true);
    if (frameW < 120 || floorY < 120) return false;

    int n = 4;
    if (g_FifteenGrid == FIFTEEN_GRID_3X3) {
        n = 3;
    } else if (g_FifteenGrid == FIFTEEN_GRID_4X4) {
        n = 4;
    } else if (g_FifteenGrid == FIFTEEN_GRID_5X5) {
        n = 5;
    } else if (g_FifteenGrid == FIFTEEN_GRID_6X6) {
        n = 6;
    } else {
        n = 3 + (s.mixCounter++ % 4);
    }

    const bool fullScreen = (g_FifteenMode == FIFTEEN_MODE_FULLSCREEN);
    int tileW = 0, tileH = 0, boardW = 0, boardH = 0;
    IRect chosen{};
    bool anchored = false;
    uint64_t anchorOwner = 0;
    int anchorTop = 0;
    int anchorLeft = 0;

    if (fullScreen) {
        tileW = (std::max)(16, frameW / n);
        tileH = (std::max)(16, frameH / n);
        boardW = tileW * n;
        boardH = tileH * n;
        const int ox = (frameW - boardW) / 2;
        const int oy = (frameH - boardH) / 2;
        chosen = { ox, oy, ox + boardW, oy + boardH };
    } else {
        const float resScale = std::clamp(static_cast<float>(frameH) / 1080.0f, 0.45f, 2.0f);
        const float sizeMult = std::clamp(g_FifteenSize, 0.5f, 3.0f);
        int targetBoard = data->isPreview
            ? static_cast<int>(std::lround(static_cast<float>((std::min)(frameW, floorY)) * 0.72f))
            : static_cast<int>(std::lround(360.0f * resScale * sizeMult));

        const int maxDim = (std::min)(frameW - 24, floorY - 24);
        const int maxCap = (std::max)(96, maxDim);
        targetBoard = std::clamp(targetBoard, 96, maxCap);

        tileW = (std::max)(16, targetBoard / n);
        tileH = tileW;
        boardW = tileW * n;
        boardH = tileH * n;
        const int margin = (std::max)(12, frameW / 80);

        std::vector<const DesktopPlatform*> plats;
        for (const DesktopPlatform& dp : data->desktopPlatforms) {
            if (dp.owner == 0 && !dp.ledge) continue;
            const int pw = dp.rect.right - dp.rect.left;
            const int ph = (std::min)(floorY, dp.rect.bottom) - dp.rect.top;
            if (pw >= boardW + 24 && ph >= boardH + 36) {
                plats.push_back(&dp);
            }
        }

        if (!plats.empty() && (Rand() % 100) < 75) {
            for (int attempt = 0; attempt < 6; ++attempt) {
                const DesktopPlatform* dp = plats[Rand() % plats.size()];
                const int xLo = (std::max)(margin, dp->rect.left + 12);
                const int xHi = (std::min)(frameW - margin - boardW, dp->rect.right - 12 - boardW);
                const int yLo = (std::max)(margin, dp->rect.top + 8);
                const int yHi = (std::min)(floorY - margin - boardH, dp->rect.bottom - 12 - boardH);
                if (xHi < xLo || yHi < yLo) continue;
                const int x = RandRange(xLo, xHi);
                const int y = RandRange(yLo, yHi);
                IRect cand = { x, y, x + boardW, y + boardH };
                if (!OverlapsBoard(s, &b, cand) && cand != b.lastRect) {
                    chosen = cand;
                    anchored = true;
                    anchorOwner = dp->owner;
                    anchorTop = dp->rect.top;
                    anchorLeft = dp->ownerLeft;
                    break;
                }
            }
        }

        if (chosen.Empty()) {
            const int xLo = margin;
            const int xHi = (std::max)(margin, frameW - margin - boardW);
            const int yLo = margin;
            const int yHi = (std::max)(margin, floorY - margin - boardH);
            for (int attempt = 0; attempt < 8; ++attempt) {
                const int x = RandRange(xLo, xHi);
                const int y = RandRange(yLo, yHi);
                IRect cand = { x, y, x + boardW, y + boardH };
                if ((!OverlapsBoard(s, &b, cand) && cand != b.lastRect) || attempt == 7) {
                    chosen = cand;
                    break;
                }
            }
        }
    }

    if (chosen.Empty()) return false;

    b.fullScreen = fullScreen;
    b.n = n;
    b.tileW = tileW;
    b.tileH = tileH;
    b.boardW = boardW;
    b.boardH = boardH;
    b.rect = chosen;
    b.lastRect = chosen;
    b.outerBounds = {
        (std::max)(0, chosen.left - 6),
        (std::max)(0, chosen.top - 6),
        (std::min)(frameW, chosen.right + 6),
        (std::min)(frameH, chosen.bottom + 6)
    };
    b.anchored = anchored;
    b.anchorOwner = anchorOwner;
    b.anchorTop = anchorTop;
    b.anchorLeft = anchorLeft;

    const int count = n * n;
    for (int i = 0; i < count; ++i) b.tiles[i] = static_cast<uint8_t>(i);
    b.emptySlot = count - 1;
    b.sliding = false;
    b.slideT = 0.0f;
    b.moveIdx = 0;
    b.phaseTime = 0.0f;
    b.needFullDamage = true;

    GenerateShuffleMoves(b);

    if (data->canCopyDesktop) {
        b.phase = PuzzlePhase::WaitingCopy;
        data->desktopCopyRequests.push_back(b.rect);
    } else {
        SynthesizeBoardPixels(b);
        if (prewarm) {
            b.phase = PuzzlePhase::Shuffling;
            const int preMoves = (std::min)(2, static_cast<int>(b.shuffleMoves.size()));
            for (int m = 0; m < preMoves; ++m) {
                const int target = b.shuffleMoves[m];
                std::swap(b.tiles[b.emptySlot], b.tiles[target]);
                b.emptySlot = target;
                b.moveIdx = static_cast<size_t>(m + 1);
            }
        } else {
            b.phase = PuzzlePhase::FadeIn;
        }
    }
    return true;
}

void StartNextSlide(PuzzleBoard& b, const std::vector<uint8_t>& moves) {
    if (b.moveIdx >= moves.size()) return;
    const int target = static_cast<int>(moves[b.moveIdx]);
    b.sliding = true;
    b.slideFrom = target;
    b.slideTo = b.emptySlot;
    b.slideTile = b.tiles[target];
    b.slideT = 0.0f;
}

void CommitSlide(PuzzleBoard& b) {
    if (!b.sliding) return;
    std::swap(b.tiles[b.slideTo], b.tiles[b.slideFrom]);
    b.emptySlot = b.slideFrom;
    b.sliding = false;
    b.slideT = 0.0f;
    ++b.moveIdx;
}

IRect TileRect(const PuzzleBoard& b, int cellIdx) {
    const int r = cellIdx / b.n;
    const int c = cellIdx % b.n;
    const int x = b.rect.left + c * b.tileW;
    const int y = b.rect.top + r * b.tileH;
    return { x, y, x + b.tileW, y + b.tileH };
}

void AdvanceBoard(PuzzleBoard& b, FifteenState& s, ScreenData* data, int frameW, int frameH, float dt) {
    if (b.phase == PuzzlePhase::Inactive) return;
    b.phaseTime += dt;

    if (b.phase == PuzzlePhase::IdleDelay) {
        if (b.phaseTime >= b.idleDelay) {
            SpawnBoard(b, s, data, frameW, frameH, false);
        }
        return;
    }

    if (b.phase == PuzzlePhase::WaitingCopy) {
        if (b.phaseTime >= COPY_TIMEOUT_S) {
            b.phase = PuzzlePhase::IdleDelay;
            b.phaseTime = 0.0f;
            b.idleDelay = 0.5f;
        }
        return;
    }

    if (b.phase == PuzzlePhase::FadeIn) {
        s.damage.Add(b.outerBounds);
        if (b.phaseTime >= FADE_IN_S) {
            b.phase = PuzzlePhase::Shuffling;
            b.phaseTime = 0.0f;
            b.moveIdx = 0;
            b.needFullDamage = true;
        }
        return;
    }

    const float spd = std::clamp(g_FifteenSpeed, 0.3f, 3.0f);

    if (b.phase == PuzzlePhase::Shuffling) {
        if (b.needFullDamage) {
            s.damage.Add(b.outerBounds);
            b.needFullDamage = false;
        }
        if (!b.sliding) {
            if (b.moveIdx >= b.shuffleMoves.size()) {
                BuildSolveMoves(b);
                b.phase = PuzzlePhase::PauseBeforeSolve;
                b.phaseTime = 0.0f;
                return;
            }
            StartNextSlide(b, b.shuffleMoves);
        }

        const float dur = 0.16f / spd;
        b.slideT += dt / dur;
        const IRect rFrom = TileRect(b, b.slideFrom);
        const IRect rTo = TileRect(b, b.slideTo);
        const IRect slideBox = UnionRects(rFrom, rTo);
        s.damage.Add({ slideBox.left - 4, slideBox.top - 4, slideBox.right + 4, slideBox.bottom + 4 });

        if (b.slideT >= 1.0f) {
            CommitSlide(b);
        }
        return;
    }

    if (b.phase == PuzzlePhase::PauseBeforeSolve) {
        if (b.phaseTime >= PAUSE_SOLVE_S) {
            b.phase = PuzzlePhase::Solving;
            b.phaseTime = 0.0f;
            b.moveIdx = 0;
        }
        return;
    }

    if (b.phase == PuzzlePhase::Solving) {
        if (!b.sliding) {
            if (b.moveIdx >= b.solveMoves.size()) {
                b.phase = PuzzlePhase::FadeOut;
                b.phaseTime = 0.0f;
                s.damage.Add(b.outerBounds);
                return;
            }
            StartNextSlide(b, b.solveMoves);
        }

        const float dur = 0.19f / spd;
        b.slideT += dt / dur;
        const IRect rFrom = TileRect(b, b.slideFrom);
        const IRect rTo = TileRect(b, b.slideTo);
        const IRect slideBox = UnionRects(rFrom, rTo);
        s.damage.Add({ slideBox.left - 4, slideBox.top - 4, slideBox.right + 4, slideBox.bottom + 4 });

        if (b.slideT >= 1.0f) {
            CommitSlide(b);
        }
        return;
    }

    if (b.phase == PuzzlePhase::FadeOut) {
        s.damage.Add(b.outerBounds);
        if (b.phaseTime >= FADE_OUT_S) {
            b.phase = PuzzlePhase::IdleDelay;
            b.phaseTime = 0.0f;
            b.idleDelay = 0.35f + static_cast<float>(Rand() % 80) * 0.01f;
        }
    }
}

// Fast-path tile seam + bevel overlay only (used during FadeIn/FadeOut over live desktop)
void DrawTileOverlayOnly(const Frame& f, const PuzzleBoard& b, const IRect& clip,
                         uint8_t tileVal, int dstLeft, int dstTop, int uiAlpha) {
    if (uiAlpha <= 0) return;
    const int tw = b.tileW;
    const int th = b.tileH;
    const IRect fullBox = IntersectRects({ dstLeft, dstTop, dstLeft + tw, dstTop + th }, clip);
    if (fullBox.Empty()) return;

    const uint32_t seamCol = PremulARGB(static_cast<uint8_t>((225 * uiAlpha) / 255), 10, 12, 18);
    const uint32_t hiCol = PremulARGB(static_cast<uint8_t>((70 * uiAlpha) / 255), 255, 255, 255);
    const uint32_t loCol = PremulARGB(static_cast<uint8_t>((85 * uiAlpha) / 255), 0, 0, 0);

    for (int y = fullBox.top; y < fullBox.bottom; ++y) {
        const int ly = y - dstTop;
        uint32_t* row = f.Row(y);
        if (ly == 0 || ly == th - 1) {
            for (int x = fullBox.left; x < fullBox.right; ++x) BlendPremul(row[x], seamCol);
        } else if (ly == 1 || ly == th - 2) {
            const uint32_t bev = (ly == 1) ? hiCol : loCol;
            for (int x = fullBox.left; x < fullBox.right; ++x) {
                const int lx = x - dstLeft;
                if (lx == 0 || lx == tw - 1) BlendPremul(row[x], seamCol);
                else BlendPremul(row[x], bev);
            }
        } else {
            if (dstLeft >= fullBox.left && dstLeft < fullBox.right) BlendPremul(row[dstLeft], seamCol);
            if (dstLeft + 1 >= fullBox.left && dstLeft + 1 < fullBox.right) BlendPremul(row[dstLeft + 1], hiCol);
            if (dstLeft + tw - 2 >= fullBox.left && dstLeft + tw - 2 < fullBox.right) BlendPremul(row[dstLeft + tw - 2], loCol);
            if (dstLeft + tw - 1 >= fullBox.left && dstLeft + tw - 1 < fullBox.right) BlendPremul(row[dstLeft + tw - 1], seamCol);
        }
    }

    if (g_FifteenShowNumbers && tileVal < b.n * b.n - 1) {
        DrawTileNumber(f, clip, dstLeft, dstTop, static_cast<int>(tileVal) + 1, uiAlpha);
    }
}

void DrawTilePixels(const Frame& f, const PuzzleBoard& b, const IRect& clip,
                    uint8_t tileVal, int dstLeft, int dstTop, int tileAlpha, int bevelAlpha, bool movingShadow) {
    if (tileAlpha <= 0) return;
    const int n = b.n;
    const int tw = b.tileW;
    const int th = b.tileH;
    const int srcCol = tileVal % n;
    const int srcRow = tileVal / n;
    const int srcX0 = srcCol * tw;
    const int srcY0 = srcRow * th;

    const IRect tileBox = { dstLeft + 1, dstTop + 1, dstLeft + tw - 1, dstTop + th - 1 };
    const IRect hit = IntersectRects(tileBox, clip);
    if (hit.Empty()) return;

    if (movingShadow && tileAlpha > 80) {
        const IRect shBox = IntersectRects({ dstLeft + 2, dstTop + 2, dstLeft + tw + 2, dstTop + th + 2 }, clip);
        if (!shBox.Empty()) {
            const uint32_t shCol = PremulARGB(static_cast<uint8_t>((75 * tileAlpha) / 255), 4, 6, 10);
            for (int y = shBox.top; y < shBox.bottom; ++y) {
                if (y < tileBox.bottom - 1 && shBox.right <= tileBox.right) continue;
                uint32_t* row = f.Row(y);
                for (int x = shBox.left; x < shBox.right; ++x) {
                    if (x >= tileBox.left && x < tileBox.right && y >= tileBox.top && y < tileBox.bottom) continue;
                    BlendPremul(row[x], shCol);
                }
            }
        }
    }

    const int hiDelta = (34 * bevelAlpha) / 255;
    const int loDelta = -(42 * bevelAlpha) / 255;

    for (int y = hit.top; y < hit.bottom; ++y) {
        const int ly = y - dstTop;
        const int sy = srcY0 + ly;
        const uint32_t* srcRowPtr = b.px.data() + static_cast<size_t>(sy) * b.boardW;
        uint32_t* dstRow = f.Row(y);

        const bool isTopBev = (bevelAlpha > 0 && ly == 1);
        const bool isBotBev = (bevelAlpha > 0 && ly == th - 2);

        if (tileAlpha == 255 && !isTopBev && !isBotBev) {
            // Fast opaque interior row copy
            for (int x = hit.left; x < hit.right; ++x) {
                const int sx = srcX0 + (x - dstLeft);
                dstRow[x] = 0xFF000000u | (srcRowPtr[sx] & 0x00FFFFFFu);
            }
            if (bevelAlpha > 0) {
                if (dstLeft + 1 >= hit.left && dstLeft + 1 < hit.right) {
                    const uint32_t rgb = AdjustBrightness(srcRowPtr[srcX0 + 1], hiDelta);
                    dstRow[dstLeft + 1] = 0xFF000000u | rgb;
                }
                if (dstLeft + tw - 2 >= hit.left && dstLeft + tw - 2 < hit.right) {
                    const uint32_t rgb = AdjustBrightness(srcRowPtr[srcX0 + tw - 2], loDelta);
                    dstRow[dstLeft + tw - 2] = 0xFF000000u | rgb;
                }
            }
        } else {
            for (int x = hit.left; x < hit.right; ++x) {
                const int lx = x - dstLeft;
                const int sx = srcX0 + lx;
                uint32_t rgb = srcRowPtr[sx];

                if (bevelAlpha > 0) {
                    int delta = 0;
                    if (isTopBev || lx == 1) delta = hiDelta;
                    else if (isBotBev || lx == tw - 2) delta = loDelta;
                    if (delta != 0) rgb = AdjustBrightness(rgb, delta);
                }

                if (tileAlpha == 255) {
                    dstRow[x] = 0xFF000000u | (rgb & 0x00FFFFFFu);
                } else {
                    const uint32_t premul = PremulARGB(
                        static_cast<uint8_t>(tileAlpha),
                        static_cast<uint8_t>((rgb >> 16) & 0xFFu),
                        static_cast<uint8_t>((rgb >> 8) & 0xFFu),
                        static_cast<uint8_t>(rgb & 0xFFu));
                    BlendPremul(dstRow[x], premul);
                }
            }
        }
    }

    if (g_FifteenShowNumbers && tileVal < n * n - 1) {
        const int numAlpha = (tileAlpha * bevelAlpha) / 255;
        DrawTileNumber(f, clip, dstLeft, dstTop, static_cast<int>(tileVal) + 1, numAlpha);
    }
}

void DrawEmptySlotBg(const Frame& f, const IRect& area, int gapAlpha) {
    if (area.Empty() || gapAlpha <= 0 || g_FifteenGapStyle == FIFTEEN_GAP_TRANSPARENT) return;
    for (int y = area.top; y < area.bottom; ++y) {
        uint32_t* row = f.Row(y);
        if (g_FifteenGapStyle == FIFTEEN_GAP_LCD) {
            for (int x = area.left; x < area.right; ++x) {
                const int sub = x % 3;
                const uint8_t r = (sub == 0) ? 16 : 6;
                const uint8_t g = (sub == 1) ? 17 : 7;
                const uint8_t bl = (sub == 2) ? 22 : 10;
                BlendPremul(row[x], PremulARGB(static_cast<uint8_t>(gapAlpha), r, g, bl));
            }
        } else {
            const uint32_t col = PremulARGB(static_cast<uint8_t>(gapAlpha), 10, 12, 18);
            for (int x = area.left; x < area.right; ++x) {
                BlendPremul(row[x], col);
            }
        }
    }
}

void DrawBoardClipped(const Frame& f, const PuzzleBoard& b, const IRect& clip, bool hasLiveDesktop) {
    if (b.phase == PuzzlePhase::Inactive || b.phase == PuzzlePhase::IdleDelay ||
        b.phase == PuzzlePhase::WaitingCopy || b.px.empty()) {
        return;
    }

    const IRect outerHit = IntersectRects(b.outerBounds, clip);
    if (outerHit.Empty()) return;

    float uiAlphaF = 1.0f;
    float gapOpenF = 1.0f;
    const bool isFade = (b.phase == PuzzlePhase::FadeIn || b.phase == PuzzlePhase::FadeOut);
    if (b.phase == PuzzlePhase::FadeIn) {
        uiAlphaF = SmoothStep(b.phaseTime / FADE_IN_S);
        gapOpenF = uiAlphaF;
    } else if (b.phase == PuzzlePhase::FadeOut) {
        uiAlphaF = 1.0f - SmoothStep(b.phaseTime / FADE_OUT_S);
        gapOpenF = uiAlphaF;
    }
    const int uiAlpha = static_cast<int>(std::lround(uiAlphaF * 255.0f));
    const int emptyTileAlpha = static_cast<int>(std::lround((1.0f - gapOpenF) * 255.0f));

    // 1. Subtle outer frame shadow & 1 px bezel
    if (uiAlpha > 0) {
        const int bezelA = (190 * uiAlpha) / 255;
        const int shadowA = (95 * uiAlpha) / 255;
        const uint32_t bezelCol = PremulARGB(static_cast<uint8_t>(bezelA), 70, 82, 108);
        const uint32_t shadowCol = PremulARGB(static_cast<uint8_t>(shadowA), 6, 8, 14);

        for (int y = outerHit.top; y < outerHit.bottom; ++y) {
            uint32_t* row = f.Row(y);
            for (int x = outerHit.left; x < outerHit.right; ++x) {
                if (x >= b.rect.left && x < b.rect.right && y >= b.rect.top && y < b.rect.bottom) continue;
                const bool isBorder = (x >= b.rect.left - 1 && x <= b.rect.right && y >= b.rect.top - 1 && y <= b.rect.bottom);
                BlendPremul(row[x], isBorder ? bezelCol : shadowCol);
            }
        }
    }

    const int count = b.n * b.n;
    const int emptyVal = count - 1;

    // Fast FadeIn / FadeOut over live desktop: only fade seams, bevels, and empty slot
    if (isFade && hasLiveDesktop) {
        if (uiAlpha > 0) {
            const IRect emptyRect = IntersectRects(TileRect(b, b.emptySlot), clip);
            DrawEmptySlotBg(f, emptyRect, (232 * uiAlpha) / 255);
            for (int cell = 0; cell < count; ++cell) {
                const IRect tr = TileRect(b, cell);
                DrawTileOverlayOnly(f, b, clip, b.tiles[cell], tr.left, tr.top, uiAlpha);
            }
        }
        return;
    }

    // 2. Interior background (recessed empty slot + 1 px dark tile seams)
    const IRect innerHit = IntersectRects(b.rect, clip);
    DrawEmptySlotBg(f, innerHit, (232 * uiAlpha) / 255);

    // 3. Stationary tiles
    for (int cell = 0; cell < count; ++cell) {
        const uint8_t val = b.tiles[cell];
        if (b.sliding && cell == b.slideFrom) continue;

        const IRect tr = TileRect(b, cell);
        if (val == emptyVal) {
            if (emptyTileAlpha > 0) {
                DrawTilePixels(f, b, clip, val, tr.left, tr.top, emptyTileAlpha, uiAlpha, false);
            }
        } else {
            DrawTilePixels(f, b, clip, val, tr.left, tr.top, 255, uiAlpha, false);
        }
    }

    // 4. Sliding tile on top
    if (b.sliding) {
        const IRect rFrom = TileRect(b, b.slideFrom);
        const IRect rTo = TileRect(b, b.slideTo);
        const float st = SmoothStep(b.slideT);
        const int curX = static_cast<int>(std::lround(rFrom.left + (rTo.left - rFrom.left) * st));
        const int curY = static_cast<int>(std::lround(rFrom.top + (rTo.top - rFrom.top) * st));
        DrawTilePixels(f, b, clip, b.slideTile, curX, curY, 255, uiAlpha, true);
    }
}

void HandlePlatformChanges(FifteenState& s, const ScreenData* data) {
    if (s.lastPlatformsVersion == data->desktopPlatformsVersion) return;
    s.lastPlatformsVersion = data->desktopPlatformsVersion;

    for (PuzzleBoard& b : s.boards) {
        if (!b.anchored || b.fullScreen || b.phase == PuzzlePhase::Inactive || b.phase == PuzzlePhase::IdleDelay) continue;
        bool valid = false;
        for (const DesktopPlatform& dp : data->desktopPlatforms) {
            if (dp.owner == b.anchorOwner &&
                std::abs(dp.rect.top - b.anchorTop) <= 4 &&
                std::abs(dp.ownerLeft - b.anchorLeft) <= 4) {
                valid = true;
                break;
            }
        }
        if (!valid) {
            if (b.phase == PuzzlePhase::WaitingCopy) {
                b.phase = PuzzlePhase::IdleDelay;
                b.phaseTime = 0.0f;
                b.idleDelay = 0.3f;
            } else if (b.phase != PuzzlePhase::FadeOut) {
                b.phase = PuzzlePhase::FadeOut;
                b.phaseTime = 0.0f;
                b.sliding = false;
                s.damage.Add(b.outerBounds);
            }
        }
    }
}

} // namespace

void RenderFifteen(const Frame& frame, ScreenData* data) {
    if (!data || frame.width <= 0 || frame.height <= 0) return;

    auto& s = data->GetCustomState<FifteenState>(FIFTEEN_ID);
    const uint64_t now = NowMs();

    const bool sizeChanged = (g_FifteenMode == FIFTEEN_MODE_REGION && std::abs(s.lastSize - g_FifteenSize) > 0.01f);
    if (s.lastW != frame.width || s.lastH != frame.height || s.lastMode != g_FifteenMode ||
        s.lastGrid != g_FifteenGrid || sizeChanged) {
        for (const PuzzleBoard& b : s.boards) {
            if (b.phase != PuzzlePhase::Inactive && b.phase != PuzzlePhase::IdleDelay && b.phase != PuzzlePhase::WaitingCopy) {
                s.damage.Add(b.outerBounds);
            }
        }
        s.lastW = frame.width;
        s.lastH = frame.height;
        s.lastMode = g_FifteenMode;
        s.lastGrid = g_FifteenGrid;
        s.lastSize = g_FifteenSize;
        s.lastShowNumbers = g_FifteenShowNumbers;
        s.lastGapStyle = g_FifteenGapStyle;
        s.boards.assign(MAX_BOARDS, PuzzleBoard{});
        s.lastTick = now;
        s.initialized = false;
        s.lastPlatformsVersion = data->desktopPlatformsVersion;
    }

    if (s.lastShowNumbers != g_FifteenShowNumbers || s.lastGapStyle != g_FifteenGapStyle) {
        s.lastShowNumbers = g_FifteenShowNumbers;
        s.lastGapStyle = g_FifteenGapStyle;
        for (const PuzzleBoard& b : s.boards) {
            if (b.phase != PuzzlePhase::Inactive && b.phase != PuzzlePhase::IdleDelay && b.phase != PuzzlePhase::WaitingCopy) {
                s.damage.Add(b.outerBounds);
            }
        }
    }

    const float dt = static_cast<float>((std::min)(now - s.lastTick, static_cast<uint64_t>(100))) / 1000.0f;
    s.lastTick = now;

    if (!data->desktopCopies.empty()) {
        for (PuzzleBoard& b : s.boards) {
            if (b.phase != PuzzlePhase::WaitingCopy) continue;
            const size_t expected = static_cast<size_t>(b.boardW) * b.boardH;
            for (ScreenData::DesktopCopy& copy : data->desktopCopies) {
                if (copy.rect == b.rect && copy.px.size() == expected) {
                    b.px = std::move(copy.px);
                    b.phase = PuzzlePhase::FadeIn;
                    b.phaseTime = 0.0f;
                    s.damage.Add(b.outerBounds);
                    break;
                }
            }
        }
        data->desktopCopies.clear();
    }

    HandlePlatformChanges(s, data);

    const int targetCount = (data->isPreview || g_FifteenMode == FIFTEEN_MODE_FULLSCREEN)
        ? 1
        : std::clamp(g_FifteenCount, 1, MAX_BOARDS);

    if (!s.initialized) {
        s.initialized = true;
        for (int i = 0; i < targetCount; ++i) {
            if (i == 0) {
                SpawnBoard(s.boards[i], s, data, frame.width, frame.height, !data->canCopyDesktop);
            } else {
                s.boards[i].phase = PuzzlePhase::IdleDelay;
                s.boards[i].phaseTime = 0.0f;
                s.boards[i].idleDelay = static_cast<float>(i) * 0.9f;
            }
        }
    }

    for (int i = 0; i < MAX_BOARDS; ++i) {
        if (i < targetCount && s.boards[i].phase == PuzzlePhase::Inactive) {
            s.boards[i].phase = PuzzlePhase::IdleDelay;
            s.boards[i].phaseTime = 0.0f;
            s.boards[i].idleDelay = 0.3f + static_cast<float>(i) * 0.5f;
        } else if (i >= targetCount && s.boards[i].phase != PuzzlePhase::Inactive) {
            if (s.boards[i].phase != PuzzlePhase::IdleDelay && s.boards[i].phase != PuzzlePhase::WaitingCopy) {
                s.damage.Add(s.boards[i].outerBounds);
            }
            s.boards[i].phase = PuzzlePhase::Inactive;
        }
    }

    for (PuzzleBoard& b : s.boards) {
        AdvanceBoard(b, s, data, frame.width, frame.height, dt);
    }

    s.damage.Begin(frame, *data);

    const bool hasLiveDesktop = data->canCopyDesktop;
    if (data->dirtyAll) {
        const IRect full = frame.Bounds();
        for (const PuzzleBoard& b : s.boards) {
            DrawBoardClipped(frame, b, full, hasLiveDesktop);
        }
    } else {
        for (const IRect& r : data->dirtyRects) {
            for (const PuzzleBoard& b : s.boards) {
                DrawBoardClipped(frame, b, r, hasLiveDesktop);
            }
        }
    }
}

REGISTER_SCREENSAVER(
    FIFTEEN_ID,
    L"Sliding Tile Puzzle",
    "fifteen",
    { "puzzle", "slide", "15puzzle" },
    WRAP_FRAME(RenderFifteen),
    GetFifteenSettings(),
    true,
    true
);
