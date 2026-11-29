#include "framework.h"
#include "ScreensaverRegistry.h"
#include "ScreenData.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <numeric>
#include <queue>
#include <random>
#include <vector>

namespace {

// ============================================================================
// VIRTUAL ARCADE RESOLUTION & COLOR PALETTE (360p Crisp Pixel Arcade)
// Matches Sorting Algorithms' obsidian/cyan neon pixel aesthetic at a sharper
// 360p virtual resolution (640x360 = exact 1/3 of 1080p) for clean lines/circles.
// ============================================================================
constexpr int modeId = 38;

static constexpr int BASE_ARCADE_H = 360;
static constexpr int MIN_ARCADE_W  = 360;
static constexpr int MAX_ARCADE_W  = 900;

static constexpr uint32_t COL_BLACK          = 0xFF050508;
static constexpr uint32_t COL_WHITE          = 0xFFFFFFFF;
static constexpr uint32_t COL_CYAN_NEON      = 0xFF00E5FF;
static constexpr uint32_t COL_CYAN_CORE      = 0xFF80D8FF;
static constexpr uint32_t COL_CYAN_GLOW      = 0xFF003B52;
static constexpr uint32_t COL_TEAL_VISITED   = 0xFF009688;
static constexpr uint32_t COL_TEAL_EDGE      = 0xFF006D60;
static constexpr uint32_t COL_VIOLET_BACK    = 0xFFAB47BC;
static constexpr uint32_t COL_VIOLET_EDGE    = 0xFF6A2988;
static constexpr uint32_t COL_MAGENTA_WAVE   = 0xFFE040FB;
static constexpr uint32_t COL_MAGENTA_GLOW   = 0xFF4A145C;
static constexpr uint32_t COL_BORDER_OUTER   = 0xFF1C2848;
static constexpr uint32_t COL_BORDER_INNER   = 0xFF00E5FF;
static constexpr uint32_t COL_CRIMSON        = 0xFFFF1744;
static constexpr uint32_t COL_CRIMSON_GLOW   = 0xFF66081E;
static constexpr uint32_t COL_GOLD           = 0xFFFFD700;
static constexpr uint32_t COL_GOLD_GLOW      = 0xFF554200;
static constexpr uint32_t COL_GREEN_LIME     = 0xFF00FF66;
static constexpr uint32_t COL_GREEN_EMERALD  = 0xFF00E676;
static constexpr uint32_t COL_GRAY_LIGHT     = 0xFFB0B0C0;
static constexpr uint32_t COL_GRID_LINE      = 0xFF0C1322;
static constexpr uint32_t COL_IDLE_EDGE      = 0xFF1D2F4A;
static constexpr uint32_t COL_IDLE_NODE      = 0xFF283E5E;
static constexpr uint32_t COL_IDLE_CORE      = 0xFF4F76A6;

enum Algorithm { BFS, DFS, TwoWay, Dijkstra, AStar, Kruskal };

static const char* ALGO_NAMES[6] = {
    "BREADTH-FIRST SEARCH",
    "DEPTH-FIRST SEARCH",
    "BIDIRECTIONAL BFS",
    "DIJKSTRA SHORTEST",
    "A* HEURISTIC",
    "KRUSKAL MST"
};

static const char* ALGO_CUES[6] = {
    "O(V+E) LAYER WAVE",
    "O(V+E) DEEP BRANCH",
    "O(V+E) DUAL WAVE",
    "O(E LOG V) MIN COST",
    "O(E LOG V) GOAL GUIDED",
    "O(E LOG E) SPAN TREE"
};

enum Mark : unsigned char { Idle, Frontier, Visited, Reverse, Result, Rejected };

struct Edge { int a, b; double weight; };
struct Link { int node, edge; };

struct Frame {
    std::vector<Mark> nodes, edges;
    int tip = -1;
    int edge = -1;
    int metric = 0;
    int backtracks = 0;
    const char* action = "READY";
};

struct Graph {
    std::vector<POINT> points;
    std::vector<Edge> edges;
    std::vector<std::vector<Link>> links;
    int start = 0;
    int goal = 0;
};

struct GraphSparkle {
    float x, y;
    float vx, vy;
    int life;
    int maxLife;
    uint32_t color;
};

struct GraphState {
    int virtualW = 640;
    int virtualH = BASE_ARCADE_H;
    std::vector<uint32_t> fb;

    std::mt19937 rng{ std::random_device{}() };
    std::array<Algorithm, 6> order{ BFS, DFS, TwoWay, Dijkstra, AStar, Kruskal };
    size_t round = order.size();
    double began = 0.0;
    double lastTime = 0.0;
    size_t lastFrameIdx = SIZE_MAX;
    bool celebrated = false;

    Graph graph;
    std::vector<Frame> frames;
    std::vector<GraphSparkle> sparkles;
    bool initialized = false;
};

// ============================================================================
// RETRO 5x7 ARCADE BITMAP FONT
// ============================================================================
static const uint8_t* GetGlyph(char c) {
    static const uint8_t GLYPH_BLANK[7] = { 0 };
    if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
    switch (c) {
    case '0': { static const uint8_t g[7] = { 0x1F, 0x11, 0x13, 0x15, 0x19, 0x11, 0x1F }; return g; }
    case '1': { static const uint8_t g[7] = { 0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x0E }; return g; }
    case '2': { static const uint8_t g[7] = { 0x1F, 0x01, 0x01, 0x1F, 0x10, 0x10, 0x1F }; return g; }
    case '3': { static const uint8_t g[7] = { 0x1F, 0x01, 0x01, 0x1F, 0x01, 0x01, 0x1F }; return g; }
    case '4': { static const uint8_t g[7] = { 0x11, 0x11, 0x11, 0x1F, 0x01, 0x01, 0x01 }; return g; }
    case '5': { static const uint8_t g[7] = { 0x1F, 0x10, 0x10, 0x1F, 0x01, 0x01, 0x1F }; return g; }
    case '6': { static const uint8_t g[7] = { 0x1F, 0x10, 0x10, 0x1F, 0x11, 0x11, 0x1F }; return g; }
    case '7': { static const uint8_t g[7] = { 0x1F, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08 }; return g; }
    case '8': { static const uint8_t g[7] = { 0x1F, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x1F }; return g; }
    case '9': { static const uint8_t g[7] = { 0x1F, 0x11, 0x11, 0x1F, 0x01, 0x01, 0x1F }; return g; }
    case 'A': { static const uint8_t g[7] = { 0x0E, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11 }; return g; }
    case 'B': { static const uint8_t g[7] = { 0x1E, 0x11, 0x11, 0x1E, 0x11, 0x11, 0x1E }; return g; }
    case 'C': { static const uint8_t g[7] = { 0x0F, 0x10, 0x10, 0x10, 0x10, 0x10, 0x0F }; return g; }
    case 'D': { static const uint8_t g[7] = { 0x1E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x1E }; return g; }
    case 'E': { static const uint8_t g[7] = { 0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x1F }; return g; }
    case 'F': { static const uint8_t g[7] = { 0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x10 }; return g; }
    case 'G': { static const uint8_t g[7] = { 0x0F, 0x10, 0x10, 0x17, 0x11, 0x11, 0x0F }; return g; }
    case 'H': { static const uint8_t g[7] = { 0x11, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11 }; return g; }
    case 'I': { static const uint8_t g[7] = { 0x0E, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0E }; return g; }
    case 'J': { static const uint8_t g[7] = { 0x01, 0x01, 0x01, 0x01, 0x11, 0x11, 0x0E }; return g; }
    case 'K': { static const uint8_t g[7] = { 0x11, 0x12, 0x14, 0x18, 0x14, 0x12, 0x11 }; return g; }
    case 'L': { static const uint8_t g[7] = { 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x1F }; return g; }
    case 'M': { static const uint8_t g[7] = { 0x11, 0x1B, 0x15, 0x15, 0x11, 0x11, 0x11 }; return g; }
    case 'N': { static const uint8_t g[7] = { 0x11, 0x19, 0x15, 0x13, 0x11, 0x11, 0x11 }; return g; }
    case 'O': { static const uint8_t g[7] = { 0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E }; return g; }
    case 'P': { static const uint8_t g[7] = { 0x1E, 0x11, 0x11, 0x1E, 0x10, 0x10, 0x10 }; return g; }
    case 'Q': { static const uint8_t g[7] = { 0x0E, 0x11, 0x11, 0x11, 0x15, 0x12, 0x0D }; return g; }
    case 'R': { static const uint8_t g[7] = { 0x1E, 0x11, 0x11, 0x1E, 0x14, 0x12, 0x11 }; return g; }
    case 'S': { static const uint8_t g[7] = { 0x0F, 0x10, 0x10, 0x0E, 0x01, 0x01, 0x1E }; return g; }
    case 'T': { static const uint8_t g[7] = { 0x1F, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04 }; return g; }
    case 'U': { static const uint8_t g[7] = { 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E }; return g; }
    case 'V': { static const uint8_t g[7] = { 0x11, 0x11, 0x11, 0x11, 0x11, 0x0A, 0x04 }; return g; }
    case 'W': { static const uint8_t g[7] = { 0x11, 0x11, 0x11, 0x15, 0x15, 0x1B, 0x11 }; return g; }
    case 'X': { static const uint8_t g[7] = { 0x11, 0x11, 0x0A, 0x04, 0x0A, 0x11, 0x11 }; return g; }
    case 'Y': { static const uint8_t g[7] = { 0x11, 0x11, 0x0A, 0x04, 0x04, 0x04, 0x04 }; return g; }
    case 'Z': { static const uint8_t g[7] = { 0x1F, 0x01, 0x02, 0x04, 0x08, 0x10, 0x1F }; return g; }
    case '-': { static const uint8_t g[7] = { 0x00, 0x00, 0x00, 0x1F, 0x00, 0x00, 0x00 }; return g; }
    case '+': { static const uint8_t g[7] = { 0x00, 0x04, 0x04, 0x1F, 0x04, 0x04, 0x00 }; return g; }
    case '*': { static const uint8_t g[7] = { 0x00, 0x15, 0x0E, 0x1F, 0x0E, 0x15, 0x00 }; return g; }
    case ':': { static const uint8_t g[7] = { 0x00, 0x0C, 0x0C, 0x00, 0x0C, 0x0C, 0x00 }; return g; }
    case '.': { static const uint8_t g[7] = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x0C, 0x0C }; return g; }
    case ',': { static const uint8_t g[7] = { 0x00, 0x00, 0x00, 0x00, 0x04, 0x04, 0x08 }; return g; }
    case '(': { static const uint8_t g[7] = { 0x02, 0x04, 0x08, 0x08, 0x08, 0x04, 0x02 }; return g; }
    case ')': { static const uint8_t g[7] = { 0x08, 0x04, 0x02, 0x02, 0x02, 0x04, 0x08 }; return g; }
    case '/': { static const uint8_t g[7] = { 0x01, 0x02, 0x04, 0x08, 0x10, 0x00, 0x00 }; return g; }
    case '!': { static const uint8_t g[7] = { 0x04, 0x04, 0x04, 0x04, 0x04, 0x00, 0x04 }; return g; }
    default:  return GLYPH_BLANK;
    }
}

// ============================================================================
// CRISP PIXEL-ART PRIMITIVES (Bresenham + Phosphor Glow + Midpoint Circle)
// ============================================================================
static inline void PutPixel(GraphState& s, int x, int y, uint32_t color) {
    if (x >= 0 && x < s.virtualW && y >= 0 && y < s.virtualH) {
        s.fb[y * s.virtualW + x] = color;
    }
}

static inline void PutGlowPixel(GraphState& s, int x, int y, uint32_t addCol) {
    if (x >= 0 && x < s.virtualW && y >= 0 && y < s.virtualH) {
        uint32_t& dst = s.fb[y * s.virtualW + x];
        uint32_t r = (std::min)(255u, ((dst >> 16) & 0xFF) + ((addCol >> 16) & 0xFF));
        uint32_t g = (std::min)(255u, ((dst >> 8)  & 0xFF) + ((addCol >> 8)  & 0xFF));
        uint32_t b = (std::min)(255u, (dst & 0xFF)         + (addCol & 0xFF));
        dst = 0xFF000000u | (r << 16) | (g << 8) | b;
    }
}

static inline uint32_t ScaleColor(uint32_t col, int num, int den) {
    uint32_t r = (((col >> 16) & 0xFF) * num) / den;
    uint32_t g = (((col >> 8)  & 0xFF) * num) / den;
    uint32_t b = ((col & 0xFF)         * num) / den;
    return 0xFF000000u | (r << 16) | (g << 8) | b;
}

static void FillRect(GraphState& s, int x1, int y1, int x2, int y2, uint32_t col) {
    if (x1 > x2) std::swap(x1, x2);
    if (y1 > y2) std::swap(y1, y2);
    x1 = (std::max)(0, x1);
    y1 = (std::max)(0, y1);
    x2 = (std::min)(s.virtualW - 1, x2);
    y2 = (std::min)(s.virtualH - 1, y2);
    for (int y = y1; y <= y2; ++y) {
        uint32_t* row = &s.fb[y * s.virtualW];
        for (int x = x1; x <= x2; ++x) row[x] = col;
    }
}

static inline void DrawHLine(GraphState& s, int x1, int x2, int y, uint32_t col) {
    if (y < 0 || y >= s.virtualH) return;
    if (x1 > x2) std::swap(x1, x2);
    x1 = (std::max)(0, x1);
    x2 = (std::min)(s.virtualW - 1, x2);
    uint32_t* row = &s.fb[y * s.virtualW];
    for (int x = x1; x <= x2; ++x) row[x] = col;
}

static inline void DrawVLine(GraphState& s, int x, int y1, int y2, uint32_t col) {
    if (x < 0 || x >= s.virtualW) return;
    if (y1 > y2) std::swap(y1, y2);
    y1 = (std::max)(0, y1);
    y2 = (std::min)(s.virtualH - 1, y2);
    for (int y = y1; y <= y2; ++y) s.fb[y * s.virtualW + x] = col;
}

static void DrawLine(GraphState& s, int x1, int y1, int x2, int y2, uint32_t color) {
    int dx = std::abs(x2 - x1), sx = x1 < x2 ? 1 : -1;
    int dy = -std::abs(y2 - y1), sy = y1 < y2 ? 1 : -1;
    int err = dx + dy;
    int x = x1, y = y1;
    while (true) {
        PutPixel(s, x, y, color);
        if (x == x2 && y == y2) break;
        int e2 = 2 * err;
        if (e2 >= dy) { err += dy; x += sx; }
        if (e2 <= dx) { err += dx; y += sy; }
    }
}

static void DrawDashedLine(GraphState& s, int x1, int y1, int x2, int y2, uint32_t color, int onLen, int offLen) {
    int dx = std::abs(x2 - x1), sx = x1 < x2 ? 1 : -1;
    int dy = -std::abs(y2 - y1), sy = y1 < y2 ? 1 : -1;
    int err = dx + dy;
    int x = x1, y = y1;
    int step = 0;
    const int period = onLen + offLen;
    while (true) {
        if ((step % period) < onLen) PutPixel(s, x, y, color);
        if (x == x2 && y == y2) break;
        int e2 = 2 * err;
        if (e2 >= dy) { err += dy; x += sx; }
        if (e2 <= dx) { err += dx; y += sy; }
        ++step;
    }
}

static void DrawGlowLine(GraphState& s, int x1, int y1, int x2, int y2, uint32_t coreCol, uint32_t glowCol, bool thick) {
    if (glowCol != 0) {
        int dx = std::abs(x2 - x1), sx = x1 < x2 ? 1 : -1;
        int dy = -std::abs(y2 - y1), sy = y1 < y2 ? 1 : -1;
        int err = dx + dy;
        int x = x1, y = y1;
        while (true) {
            PutGlowPixel(s, x + 1, y, glowCol);
            PutGlowPixel(s, x - 1, y, glowCol);
            PutGlowPixel(s, x, y + 1, glowCol);
            PutGlowPixel(s, x, y - 1, glowCol);
            if (x == x2 && y == y2) break;
            int e2 = 2 * err;
            if (e2 >= dy) { err += dy; x += sx; }
            if (e2 <= dx) { err += dx; y += sy; }
        }
    }
    if (thick) {
        int adx = std::abs(x2 - x1);
        int ady = std::abs(y2 - y1);
        if (adx >= ady) {
            DrawLine(s, x1, y1 - 1, x2, y2 - 1, coreCol);
            DrawLine(s, x1, y1 + 1, x2, y2 + 1, coreCol);
        } else {
            DrawLine(s, x1 - 1, y1, x2 - 1, y2, coreCol);
            DrawLine(s, x1 + 1, y1, x2 + 1, y2, coreCol);
        }
    }
    DrawLine(s, x1, y1, x2, y2, coreCol);
}

static void DrawDisc(GraphState& s, int cx, int cy, int r, uint32_t fillCol, uint32_t coreCol) {
    const int r2 = r * r;
    for (int dy = -r; dy <= r; ++dy) {
        for (int dx = -r; dx <= r; ++dx) {
            if (dx * dx + dy * dy <= r2) {
                PutPixel(s, cx + dx, cy + dy, fillCol);
            }
        }
    }
    if (coreCol != 0) {
        PutPixel(s, cx, cy, coreCol);
        if (r >= 4) {
            PutPixel(s, cx - 1, cy, coreCol);
            PutPixel(s, cx + 1, cy, coreCol);
            PutPixel(s, cx, cy - 1, coreCol);
            PutPixel(s, cx, cy + 1, coreCol);
        }
    }
}

// 8-way symmetric Midpoint Circle Algorithm: crisp continuous 1px pixel ring, never torn
static void DrawPixelRing(GraphState& s, int cx, int cy, int r, uint32_t col) {
    if (r <= 0) return;
    int x = 0;
    int y = r;
    int d = 1 - r;
    auto plot8 = [&](int px, int py) {
        PutPixel(s, cx + px, cy + py, col);
        PutPixel(s, cx - px, cy + py, col);
        PutPixel(s, cx + px, cy - py, col);
        PutPixel(s, cx - px, cy - py, col);
        PutPixel(s, cx + py, cy + px, col);
        PutPixel(s, cx - py, cy + px, col);
        PutPixel(s, cx + py, cy - px, col);
        PutPixel(s, cx - py, cy - px, col);
    };
    while (x <= y) {
        plot8(x, y);
        if (d < 0) {
            d += 2 * x + 3;
        } else {
            d += 2 * (x - y) + 5;
            --y;
        }
        ++x;
    }
}

static void DrawText(GraphState& s, int x, int y, const char* str, uint32_t color) {
    int curX = x;
    while (*str) {
        if (*str != ' ') {
            const uint8_t* glyph = GetGlyph(*str);
            for (int r = 0; r < 7; ++r) {
                uint8_t rowBits = glyph[r];
                for (int c = 0; c < 5; ++c) {
                    if ((rowBits >> (4 - c)) & 1) {
                        PutPixel(s, curX + c, y + r, color);
                    }
                }
            }
        }
        curX += 6;
        str++;
    }
}

// ============================================================================
// ARENA LAYOUT & PROCEDURAL GRAPH GENERATION
// ============================================================================
static void GetArenaBounds(const GraphState& s, int& ax1, int& ay1, int& ax2, int& ay2) {
    ax1 = 15;
    ay1 = 28;
    ax2 = s.virtualW - 16;
    ay2 = s.virtualH - 12;
}

static Graph MakeGraph(const GraphState& s, std::mt19937& rng) {
    Graph g;
    int ax1, ay1, ax2, ay2;
    GetArenaBounds(s, ax1, ay1, ax2, ay2);

    // Fill the entire arena edge-to-edge with only minimal node/pulse clearance (14 px)
    const int gx0 = ax1 + 14;
    const int gx1 = ax2 - 14;
    const int gy0 = ay1 + 14;
    const int gy1 = ay2 - 14;
    const int gw = gx1 - gx0;
    const int gh = gy1 - gy0;

    const int cols = std::clamp(gw / 44 + 1, 5, 18);
    const int rows = std::clamp(gh / 42 + 1, 4, 8);
    const double stepX = (cols > 1) ? static_cast<double>(gw) / (cols - 1) : 0.0;
    const double stepY = (rows > 1) ? static_cast<double>(gh) / (rows - 1) : 0.0;

    std::uniform_real_distribution<double> jitter(-0.38, 0.38);
    for (int y = 0; y < rows; ++y) {
        for (int x = 0; x < cols; ++x) {
            double jx = (x == 0 || x == cols - 1) ? jitter(rng) * 0.14 : jitter(rng);
            double jy = (y == 0 || y == rows - 1) ? jitter(rng) * 0.25 : jitter(rng);
            int px = std::clamp(static_cast<int>(std::round(gx0 + (x + jx) * stepX)), gx0, gx1);
            int py = std::clamp(static_cast<int>(std::round(gy0 + (y + jy) * stepY)), gy0, gy1);
            g.points.push_back({ px, py });
        }
    }

    const int nNodes = static_cast<int>(g.points.size());
    g.links.resize(nNodes);

    std::vector<std::pair<int, int>> candidates;
    candidates.reserve(static_cast<size_t>(nNodes) * 3);
    for (int y = 0; y < rows; ++y) {
        for (int x = 0; x < cols; ++x) {
            int i = y * cols + x;
            if (x + 1 < cols) candidates.emplace_back(i, i + 1);
            if (y + 1 < rows) candidates.emplace_back(i, i + cols);
            if (x + 1 < cols && y + 1 < rows) {
                if (rng() % 2) candidates.emplace_back(i, i + cols + 1);
                else candidates.emplace_back(i + 1, i + cols);
            }
        }
    }
    std::shuffle(candidates.begin(), candidates.end(), rng);

    std::vector<int> dsu(nNodes);
    std::iota(dsu.begin(), dsu.end(), 0);
    auto findRoot = [&](int x) {
        while (dsu[x] != x) {
            dsu[x] = dsu[dsu[x]];
            x = dsu[x];
        }
        return x;
    };

    auto connect = [&](int a, int b) {
        int id = static_cast<int>(g.edges.size());
        POINT p = g.points[a], q = g.points[b];
        g.edges.push_back({ a, b, std::hypot(double(p.x - q.x), double(p.y - q.y)) });
        g.links[a].push_back({ b, id });
        g.links[b].push_back({ a, id });
    };

    std::vector<bool> used(candidates.size(), false);
    for (size_t k = 0; k < candidates.size(); ++k) {
        int ra = findRoot(candidates[k].first);
        int rb = findRoot(candidates[k].second);
        if (ra != rb) {
            dsu[rb] = ra;
            connect(candidates[k].first, candidates[k].second);
            used[k] = true;
        }
    }
    for (size_t k = 0; k < candidates.size(); ++k) {
        if (!used[k] && (rng() % 100) < 48) {
            connect(candidates[k].first, candidates[k].second);
        }
    }

    for (auto& links : g.links) std::shuffle(links.begin(), links.end(), rng);
    g.start = static_cast<int>(rng() % rows) * cols;
    g.goal  = static_cast<int>(rng() % rows) * cols + cols - 1;
    return g;
}

// ============================================================================
// ALGORITHM STEP RECORDING
// ============================================================================
using Frames = std::vector<Frame>;

static void Trace(const Graph& g, const std::vector<int>& parent, int node, Frame& f, Frames& frames) {
    f.nodes[node] = Result;
    while (parent[node] >= 0) {
        int id = parent[node];
        const auto& e = g.edges[id];
        node = (e.a == node) ? e.b : e.a;
        f.edges[id] = f.nodes[node] = Result;
        f.action = "TRACING";
        f.edge = id;
        f.tip = node;
        frames.push_back(f);
    }
}

static void Search(const Graph& g, Algorithm algo, Frame& f, Frames& frames) {
    std::vector<int> parent(g.points.size(), -1);
    if (algo == DFS) {
        auto visit = [&](auto&& self, int u) -> bool {
            f.action = "BRANCHING";
            f.edge = parent[u];
            f.nodes[u] = Frontier;
            f.tip = u;
            frames.push_back(f);
            if (u == g.goal) return true;
            for (auto [v, id] : g.links[u]) {
                if (f.nodes[v] != Idle) continue;
                parent[v] = id;
                f.edges[id] = Frontier;
                if (self(self, v)) return true;
                f.edges[id] = Visited;
                f.backtracks++;
                f.action = "BACKTRACK";
                f.edge = id;
                f.tip = u;
                frames.push_back(f);
            }
            f.nodes[u] = Visited;
            return false;
        };
        visit(visit, g.start);
    } else {
        using Entry = std::pair<double, int>;
        std::priority_queue<Entry, std::vector<Entry>, std::greater<Entry>> queue;
        std::vector<double> distance(g.points.size(), HUGE_VAL);
        distance[g.start] = 0;
        queue.emplace(0, g.start);
        while (!queue.empty()) {
            int u = queue.top().second;
            queue.pop();
            if (f.nodes[u] == Visited) continue;
            f.action = (algo == BFS) ? "LAYER WAVE" : (algo == Dijkstra) ? "MIN COST" : "HEURISTIC";
            f.metric = static_cast<int>(std::round(distance[u]));
            f.edge = parent[u];
            f.nodes[u] = Visited;
            if (parent[u] >= 0) f.edges[parent[u]] = Visited;
            f.tip = u;
            if (u == g.goal) { frames.push_back(f); break; }
            for (auto [v, id] : g.links[u]) {
                double next = distance[u] + (algo == BFS ? 1.0 : g.edges[id].weight);
                if (next >= distance[v]) continue;
                if (parent[v] >= 0) f.edges[parent[v]] = Idle;
                distance[v] = next;
                parent[v] = id;
                f.edges[id] = f.nodes[v] = Frontier;
                POINT p = g.points[v], goal = g.points[g.goal];
                double estimate = (algo == AStar) ? std::hypot(double(p.x - goal.x), double(p.y - goal.y)) : 0.0;
                queue.emplace(next + estimate, v);
            }
            frames.push_back(f);
        }
    }
    Trace(g, parent, g.goal, f, frames);
}

static void TwoWaySearch(const Graph& g, Frame& f, Frames& frames) {
    std::array<std::vector<int>, 2> parent;
    for (auto& p : parent) p.assign(g.points.size(), -2);
    std::vector<int> layer[2] = { { g.start }, { g.goal } };
    parent[0][g.start] = parent[1][g.goal] = -1;
    f.nodes[g.start] = Frontier;
    f.nodes[g.goal] = Reverse;
    for (int side = 0; !layer[side].empty(); side ^= 1) {
        std::vector<int> next;
        for (int u : layer[side]) {
            f.tip = u;
            f.edge = parent[side][u];
            f.action = side ? "GOAL WAVE" : "START WAVE";
            f.metric++;
            for (auto [v, id] : g.links[u]) {
                if (parent[side][v] != -2) continue;
                parent[side][v] = id;
                f.edges[id] = f.nodes[v] = side ? Reverse : Frontier;
                if (parent[1 - side][v] != -2) {
                    f.action = "WAVES MEET";
                    f.edge = id;
                    f.tip = v;
                    frames.push_back(f);
                    Trace(g, parent[0], v, f, frames);
                    Trace(g, parent[1], v, f, frames);
                    return;
                }
                next.push_back(v);
            }
            frames.push_back(f);
        }
        layer[side].swap(next);
    }
}

static void BuildTree(const Graph& g, Frame& f, Frames& frames) {
    std::vector<int> component(g.points.size()), order(g.edges.size());
    std::iota(component.begin(), component.end(), 0);
    std::iota(order.begin(), order.end(), 0);
    std::sort(order.begin(), order.end(), [&](int a, int b) { return g.edges[a].weight < g.edges[b].weight; });
    int accepted = 0;
    double totalWeight = 0.0;
    for (int id : order) {
        const auto& e = g.edges[id];
        int a = component[e.a], b = component[e.b];
        f.edge = id;
        f.tip = e.b;
        if (a == b) {
            f.action = "SKIP CYCLE";
            f.edges[id] = Rejected;
            frames.push_back(f);
            f.edges[id] = Idle;
        } else {
            f.action = "JOIN TREE";
            totalWeight += e.weight;
            f.metric = static_cast<int>(std::round(totalWeight));
            std::replace(component.begin(), component.end(), b, a);
            f.edges[id] = f.nodes[e.a] = f.nodes[e.b] = Result;
            frames.push_back(f);
            if (++accepted == static_cast<int>(component.size()) - 1) break;
        }
    }
}

// ============================================================================
// RETRO ARCADE ARENA & HUD RENDERING
// ============================================================================
static void DrawArcadeBorder(GraphState& s) {
    const int x1 = 12;
    const int y1 = 25;
    const int x2 = s.virtualW - 13;
    const int y2 = s.virtualH - 9;

    // Outer metallic blue bevel border (identical to Sorting Algorithms)
    DrawHLine(s, x1 + 2, x2 - 2, y1, COL_BORDER_OUTER);
    DrawHLine(s, x1 + 2, x2 - 2, y2, COL_BORDER_OUTER);
    DrawVLine(s, x1, y1 + 2, y2 - 2, COL_BORDER_OUTER);
    DrawVLine(s, x2, y1 + 2, y2 - 2, COL_BORDER_OUTER);
    PutPixel(s, x1 + 1, y1 + 1, COL_BORDER_OUTER);
    PutPixel(s, x2 - 1, y1 + 1, COL_BORDER_OUTER);
    PutPixel(s, x1 + 1, y2 - 1, COL_BORDER_OUTER);
    PutPixel(s, x2 - 1, y2 - 1, COL_BORDER_OUTER);

    // Inner bright electric cyan neon border
    const int ix1 = x1 + 2;
    const int iy1 = y1 + 2;
    const int ix2 = x2 - 2;
    const int iy2 = y2 - 2;
    DrawHLine(s, ix1 + 1, ix2 - 1, iy1, COL_BORDER_INNER);
    DrawHLine(s, ix1 + 1, ix2 - 1, iy2, COL_BORDER_INNER);
    DrawVLine(s, ix1, iy1 + 1, iy2 - 1, COL_BORDER_INNER);
    DrawVLine(s, ix2, iy1 + 1, iy2 - 1, COL_BORDER_INNER);
}

static void DrawCyberGrid(GraphState& s) {
    int ax1, ay1, ax2, ay2;
    GetArenaBounds(s, ax1, ay1, ax2, ay2);
    for (int y = ay1 + 18; y <= ay2 - 12; y += 32) {
        for (int x = ax1 + 8; x <= ax2 - 8; x += 8) {
            PutPixel(s, x, y, COL_GRID_LINE);
        }
    }
}

static void SpawnSparks(GraphState& s, float x, float y, uint32_t col, int count, float speed) {
    for (int p = 0; p < count; ++p) {
        float ang = (static_cast<float>(p) / static_cast<float>(count)) * 6.2831853f +
                    static_cast<float>(s.rng() % 100) * 0.01f;
        float sp = speed * (0.6f + static_cast<float>(s.rng() % 60) * 0.01f);
        s.sparkles.push_back({ x, y, cosf(ang) * sp, sinf(ang) * sp, 0, 14 + static_cast<int>(s.rng() % 10), col });
    }
}

// Places START / GOAL tag cleanly above or below the endpoint node, strictly
// outside the max pulse radius (9 px) and safely inside the arena borders.
static void DrawEndpointTag(GraphState& s, int px, int py, const char* tag, uint32_t color) {
    int ax1, ay1, ax2, ay2;
    GetArenaBounds(s, ax1, ay1, ax2, ay2);
    const int tw = static_cast<int>(std::strlen(tag)) * 6 - 1;
    const int tx = std::clamp(px - tw / 2, ax1 + 5, ax2 - 5 - tw);
    const int ty = (py <= ay2 - 25) ? (py + 13) : (py - 20);

    FillRect(s, tx - 2, ty - 2, tx + tw + 2, ty + 8, COL_BLACK);
    DrawHLine(s, tx - 2, tx + tw + 2, ty - 2, COL_BORDER_OUTER);
    DrawHLine(s, tx - 2, tx + tw + 2, ty + 8, COL_BORDER_OUTER);
    DrawVLine(s, tx - 2, ty - 2, ty + 8, COL_BORDER_OUTER);
    DrawVLine(s, tx + tw + 2, ty - 2, ty + 8, COL_BORDER_OUTER);
    DrawText(s, tx, ty, tag, color);
}

static void RenderArcadeFrame(GraphState& s, double playhead, size_t index, double animTime) {
    std::fill(s.fb.begin(), s.fb.end(), COL_BLACK);

    DrawArcadeBorder(s);
    DrawCyberGrid(s);

    const Frame& f = s.frames[index];
    const Algorithm algo = s.order[s.round];
    const bool finished = (index + 1 == s.frames.size());
    const bool compact = s.virtualW < 500;

    // 1. A* heuristic sightline from active tip to goal
    if (algo == AStar && !finished && f.tip >= 0 && f.tip != s.graph.goal) {
        POINT tp = s.graph.points[f.tip];
        POINT gp = s.graph.points[s.graph.goal];
        DrawDashedLine(s, tp.x, tp.y, gp.x, gp.y, 0xFF554A1C, 4, 5);
    }

    // 2. Layered pixel-art edges (Idle -> Visited/Backtrack -> Frontier/Reverse -> Rejected -> Result)
    for (int pass = 0; pass < 5; ++pass) {
        for (size_t i = 0; i < s.graph.edges.size(); ++i) {
            const Mark m = f.edges[i];
            int edgePass = 0;
            if (m == Idle) edgePass = 0;
            else if (m == Visited) edgePass = 1;
            else if (m == Frontier || m == Reverse) edgePass = 2;
            else if (m == Rejected) edgePass = 3;
            else if (m == Result) edgePass = 4;
            if (edgePass != pass) continue;

            const auto& e = s.graph.edges[i];
            POINT a = s.graph.points[e.a];
            POINT b = s.graph.points[e.b];

            if (m == Idle) {
                DrawLine(s, a.x, a.y, b.x, b.y, COL_IDLE_EDGE);
            } else if (m == Visited) {
                uint32_t col = (algo == DFS) ? COL_VIOLET_EDGE : COL_TEAL_EDGE;
                DrawLine(s, a.x, a.y, b.x, b.y, col);
            } else if (m == Frontier) {
                DrawGlowLine(s, a.x, a.y, b.x, b.y, COL_CYAN_NEON, COL_CYAN_GLOW, false);
            } else if (m == Reverse) {
                DrawGlowLine(s, a.x, a.y, b.x, b.y, COL_MAGENTA_WAVE, COL_MAGENTA_GLOW, false);
            } else if (m == Rejected) {
                DrawGlowLine(s, a.x, a.y, b.x, b.y, COL_CRIMSON, COL_CRIMSON_GLOW, false);
                int mx = (a.x + b.x) / 2;
                int my = (a.y + b.y) / 2;
                DrawLine(s, mx - 4, my - 4, mx + 4, my + 4, COL_WHITE);
                DrawLine(s, mx - 4, my + 4, mx + 4, my - 4, COL_WHITE);
            } else if (m == Result) {
                DrawGlowLine(s, a.x, a.y, b.x, b.y, COL_GOLD, COL_GOLD_GLOW, true);
                DrawLine(s, a.x, a.y, b.x, b.y, COL_WHITE);
            }
        }
    }

    // 3. Active edge tracer pulse beam
    if (!finished && f.edge >= 0) {
        const Edge& edge = s.graph.edges[f.edge];
        POINT from = s.graph.points[edge.a];
        POINT to   = s.graph.points[edge.b];
        if (edge.a == f.tip) std::swap(from, to);

        double t = (std::min)(1.0, (std::max)(0.0, (playhead - static_cast<double>(index)) * 1.4));
        int px = from.x + static_cast<int>((to.x - from.x) * t);
        int py = from.y + static_cast<int>((to.y - from.y) * t);

        uint32_t beamCol = COL_CYAN_CORE;
        uint32_t glowCol = COL_CYAN_GLOW;
        if (f.edges[f.edge] == Rejected) { beamCol = COL_CRIMSON; glowCol = COL_CRIMSON_GLOW; }
        else if (f.edges[f.edge] == Result) { beamCol = COL_GOLD; glowCol = COL_GOLD_GLOW; }
        else if (f.edges[f.edge] == Reverse) { beamCol = COL_MAGENTA_WAVE; glowCol = COL_MAGENTA_GLOW; }

        DrawGlowLine(s, from.x, from.y, px, py, beamCol, glowCol, true);
        DrawDisc(s, px, py, 2, COL_WHITE, COL_WHITE);
    }

    // 4. Endpoint badges cleanly outside pulsing rings
    if (algo != Kruskal && !compact) {
        DrawEndpointTag(s, s.graph.points[s.graph.start].x, s.graph.points[s.graph.start].y,
                        "START", COL_GREEN_LIME);
        DrawEndpointTag(s, s.graph.points[s.graph.goal].x, s.graph.points[s.graph.goal].y,
                        "GOAL", finished ? COL_GOLD : COL_CRIMSON);
    }

    // 5. Crisp Pixel-Art Nodes & Midpoint Radar Pulse Rings
    const double pulsePhase = std::fmod(animTime * 1.4, 1.0); // 0..1 smooth cycle
    const int pulseStep = static_cast<int>(pulsePhase * 4.0);  // 0, 1, 2, 3
    for (int i = 0; i < static_cast<int>(s.graph.points.size()); ++i) {
        const POINT p = s.graph.points[i];
        const bool isEndpoint = (algo != Kruskal) && (i == s.graph.start || i == s.graph.goal);
        const bool isTip = (!finished && i == f.tip);
        const Mark m = f.nodes[i];

        uint32_t fill = COL_IDLE_NODE;
        uint32_t core = COL_IDLE_CORE;
        int r = 2;

        if (m == Visited) {
            fill = (algo == DFS) ? COL_VIOLET_BACK : COL_TEAL_VISITED;
            core = COL_WHITE;
            r = 3;
        } else if (m == Frontier) {
            fill = COL_CYAN_NEON;
            core = COL_WHITE;
            r = 3;
        } else if (m == Reverse) {
            fill = COL_MAGENTA_WAVE;
            core = COL_WHITE;
            r = 3;
        } else if (m == Result) {
            fill = COL_GOLD;
            core = COL_WHITE;
            r = 3;
        }

        if (isEndpoint) {
            r = 4;
            if (i == s.graph.start) {
                fill = COL_GREEN_LIME;
                core = COL_WHITE;
            } else {
                fill = finished ? COL_GOLD : COL_CRIMSON;
                core = COL_WHITE;
            }
        }

        if (isTip) {
            r = (std::max)(r, 4);
            core = COL_WHITE;
        }

        DrawDisc(s, p.x, p.y, r, fill, core);

        if (isEndpoint) {
            DrawPixelRing(s, p.x, p.y, r + 2, fill);
            if (pulseStep > 0) {
                DrawPixelRing(s, p.x, p.y, r + 2 + pulseStep, ScaleColor(fill, 4 - pulseStep, 4));
            }
        } else if (isTip) {
            DrawPixelRing(s, p.x, p.y, r + 2 + (pulseStep & 1), COL_WHITE);
        }
    }

    // 6. Sparkle Particles
    for (const auto& sp : s.sparkles) {
        PutPixel(s, static_cast<int>(sp.x), static_cast<int>(sp.y), sp.color);
    }

    // 7. Retro Arcade Top HUD (3-Column Layout matching Sorting Algorithms)
    const int playLeft = 14;
    const int midX = s.virtualW / 2;

    // Top Left: Algorithm Name & Complexity Cue
    DrawText(s, playLeft, 4, ALGO_NAMES[algo], COL_CYAN_NEON);
    DrawText(s, playLeft, 14, ALGO_CUES[algo], COL_GRAY_LIGHT);

    // Top Center: Live Algorithm Metrics
    if (!compact) {
        const int totalNodes = static_cast<int>(f.nodes.size());
        const int discovered = totalNodes - static_cast<int>(std::count(f.nodes.begin(), f.nodes.end(), Idle));
        const int taken = static_cast<int>(std::count(f.edges.begin(), f.edges.end(), Result));

        char topMid[40];
        char botMid[40];
        if (algo == Kruskal) {
            sprintf_s(topMid, "TREES: %d", totalNodes - taken);
            sprintf_s(botMid, "MST COST: %d", f.metric);
        } else {
            sprintf_s(topMid, "VISITED: %d/%d", discovered, totalNodes);
            if (algo == BFS) sprintf_s(botMid, "DEPTH: %d", f.metric);
            else if (algo == DFS) sprintf_s(botMid, "BACKTRACKS: %d", f.backtracks);
            else if (algo == TwoWay) sprintf_s(botMid, "WAVE STEPS: %d", f.metric);
            else sprintf_s(botMid, "COST: %d", f.metric);
        }
        const int tw = static_cast<int>(std::strlen(topMid)) * 6;
        const int bw = static_cast<int>(std::strlen(botMid)) * 6;
        DrawText(s, midX - tw / 2, 4, topMid, COL_GOLD);
        DrawText(s, midX - bw / 2, 14, botMid, COL_WHITE);
    }

    // Top Right: Step Counter & Current Status
    char stepBuf[32];
    sprintf_s(stepBuf, "STEP: %zu/%zu", index + 1, s.frames.size());
    const int stepW = static_cast<int>(std::strlen(stepBuf)) * 6;
    DrawText(s, s.virtualW - playLeft - stepW, 4, stepBuf, COL_GREEN_LIME);

    char statusBuf[32];
    if (finished) {
        sprintf_s(statusBuf, "%s", (algo == Kruskal) ? "STATUS: MST READY" : "STATUS: COMPLETE");
    } else {
        sprintf_s(statusBuf, "STATUS: %s", f.action);
    }
    const int statW = static_cast<int>(std::strlen(statusBuf)) * 6;
    uint32_t statCol = finished ? COL_GREEN_EMERALD :
                       (std::strcmp(f.action, "TRACING") == 0 ? COL_GOLD :
                       (std::strcmp(f.action, "SKIP CYCLE") == 0 ? COL_CRIMSON : COL_WHITE));
    DrawText(s, s.virtualW - playLeft - statW, 14, statusBuf, statCol);
}

// ============================================================================
// MAIN SCREENSAVER ENTRY POINT
// ============================================================================
void RenderGraph(const RenderContext& ctx) {
    if (ctx.width < 1 || ctx.height < 1) return;

    auto& s = ctx.data->GetCustomState<GraphState>(modeId);

    int vH = BASE_ARCADE_H;
    int vW = static_cast<int>(static_cast<float>(BASE_ARCADE_H) * static_cast<float>(ctx.width) / static_cast<float>(ctx.height));
    if (vW < MIN_ARCADE_W) vW = MIN_ARCADE_W;
    if (vW > MAX_ARCADE_W) vW = MAX_ARCADE_W;
    if (vW % 2 != 0) vW++;

    const bool resized = !s.initialized || s.virtualW != vW || s.fb.size() != static_cast<size_t>(vW * vH);
    constexpr double step = 0.085;

    if (resized || s.frames.empty() || ctx.totalTime - s.began >= s.frames.size() * step + 2.5) {
        if (resized || ++s.round >= s.order.size()) {
            s.virtualW = vW;
            s.virtualH = vH;
            s.fb.assign(static_cast<size_t>(vW * vH), COL_BLACK);
            s.graph = MakeGraph(s, s.rng);
            std::shuffle(s.order.begin(), s.order.end(), s.rng);
            s.round = 0;
            s.initialized = true;
        }
        s.frames.clear();
        Frame f;
        f.nodes.resize(s.graph.points.size(), Idle);
        f.edges.resize(s.graph.edges.size(), Idle);
        s.frames.push_back(f);

        Algorithm algo = s.order[s.round];
        if (algo == Kruskal) BuildTree(s.graph, f, s.frames);
        else if (algo == TwoWay) TwoWaySearch(s.graph, f, s.frames);
        else Search(s.graph, algo, f, s.frames);

        s.began = ctx.totalTime;
        s.lastTime = ctx.totalTime;
        s.lastFrameIdx = SIZE_MAX;
        s.celebrated = false;
        s.sparkles.clear();
    }

    const double playhead = (std::max)(0.0, ctx.totalTime - s.began) / step;
    const size_t index = (std::min)(s.frames.size() - 1, static_cast<size_t>(playhead));
    const Frame& f = s.frames[index];
    const Algorithm algo = s.order[s.round];
    const bool finished = (index + 1 == s.frames.size());

    // Spawn step sparks on new step
    if (index != s.lastFrameIdx) {
        s.lastFrameIdx = index;
        if (!finished && f.tip >= 0 && f.tip < static_cast<int>(s.graph.points.size())) {
            POINT p = s.graph.points[f.tip];
            uint32_t spCol = COL_CYAN_CORE;
            if (f.edge >= 0) {
                Mark em = f.edges[f.edge];
                if (em == Rejected) {
                    const Edge& e = s.graph.edges[f.edge];
                    p.x = (s.graph.points[e.a].x + s.graph.points[e.b].x) / 2;
                    p.y = (s.graph.points[e.a].y + s.graph.points[e.b].y) / 2;
                    spCol = COL_CRIMSON;
                } else if (em == Result) spCol = COL_GOLD;
                else if (em == Reverse) spCol = COL_MAGENTA_WAVE;
            }
            SpawnSparks(s, static_cast<float>(p.x), static_cast<float>(p.y), spCol, 4, 1.6f);
        }
        if (finished && !s.celebrated) {
            s.celebrated = true;
            POINT center = (algo == Kruskal)
                ? POINT{ s.virtualW / 2, BASE_ARCADE_H / 2 }
                : s.graph.points[s.graph.goal];
            SpawnSparks(s, static_cast<float>(center.x), static_cast<float>(center.y), COL_GOLD, 24, 2.8f);
        }
    }

    // Update sparkle particles
    double dt = ctx.totalTime - s.lastTime;
    s.lastTime = ctx.totalTime;
    if (dt < 0.0 || dt > 0.1) dt = 0.033;
    const float stepScale = static_cast<float>(dt * 60.0);
    for (size_t i = 0; i < s.sparkles.size(); ) {
        s.sparkles[i].x += s.sparkles[i].vx * stepScale;
        s.sparkles[i].y += s.sparkles[i].vy * stepScale;
        s.sparkles[i].life++;
        if (s.sparkles[i].life >= s.sparkles[i].maxLife) {
            s.sparkles.erase(s.sparkles.begin() + i);
        } else {
            ++i;
        }
    }

    RenderArcadeFrame(s, playhead, index, ctx.totalTime);

    // Fullscreen Pixel-Perfect Stretched Blit (Matching Sorting Algorithms)
    BITMAPINFO bmi = { 0 };
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = s.virtualW;
    bmi.bmiHeader.biHeight = -s.virtualH; // Top-down DIB
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    SetStretchBltMode(ctx.hdc, COLORONCOLOR);
    StretchDIBits(
        ctx.hdc,
        ctx.rect.left, ctx.rect.top, ctx.width, ctx.height,
        0, 0, s.virtualW, s.virtualH,
        s.fb.data(),
        &bmi,
        DIB_RGB_COLORS,
        SRCCOPY
    );
}

} // namespace

REGISTER_SCREENSAVER(modeId, L"Graph Algorithms", "graph", { "graphs" }, RenderGraph, {});
