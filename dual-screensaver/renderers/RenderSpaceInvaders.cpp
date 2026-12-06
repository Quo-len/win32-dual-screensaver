#include "ScreensaverRegistry.h"
#include "ScreenData.h"
#include "PixelCanvas.h"
#include <vector>
#include <cstdlib>
#include <cmath>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <cstdint>
#include "Random.h"
#include "Clock.h"

namespace SpaceInvaders {

// ============================================================================
// VIRTUAL ARCADE RESOLUTION & COLOR PALETTE
// Authentic Retro Arcade Space Invaders & Galaga Simulation
// Virtual height is fixed at 256; virtual width adapts dynamically to monitor
// aspect ratio (e.g. 455x256 for 16:9) filling 100% of the screen with ZERO black bars.
// ============================================================================
static constexpr int BASE_ARCADE_H = 256;
static constexpr int MIN_ARCADE_W  = 256;
static constexpr int MAX_ARCADE_W  = 640;

// 32-bit ARGB Palette (Rich Arcade Neon & Metallic Palette matching Snake & Tetris)
static constexpr uint32_t COL_BLACK          = 0xFF050508;
static constexpr uint32_t COL_WHITE          = 0xFFFFFFFF;
static constexpr uint32_t COL_GREEN          = 0xFF00FF00;
static constexpr uint32_t COL_RED            = 0xFFFF2020;
static constexpr uint32_t COL_CRIMSON        = 0xFFFF1744;
static constexpr uint32_t COL_CYAN           = 0xFF00FFFF;
static constexpr uint32_t COL_CYAN_NEON      = 0xFF00E5FF;
static constexpr uint32_t COL_YELLOW         = 0xFFFFFF00;
static constexpr uint32_t COL_GOLD           = 0xFFFFD700;
static constexpr uint32_t COL_MAGENTA        = 0xFFE040FB;
static constexpr uint32_t COL_PURPLE_DEEP    = 0xFFAA00FF;
static constexpr uint32_t COL_GREEN_LIME     = 0xFF00FF66;
static constexpr uint32_t COL_GREEN_EMERALD  = 0xFF00E676;
static constexpr uint32_t COL_GREEN_DARK     = 0xFF008833;
static constexpr uint32_t COL_GREEN_DEEP     = 0xFF005520;
static constexpr uint32_t COL_GREEN_HIGHLIGHT= 0xFF69F0AE;
static constexpr uint32_t COL_GRAY_LIGHT     = 0xFFB0B0C0;
static constexpr uint32_t COL_GRAY_DARK      = 0xFF353545;
static constexpr uint32_t COL_BORDER_OUTER   = 0xFF1C2848;
static constexpr uint32_t COL_BORDER_INNER   = 0xFF00E5FF;

// ============================================================================
// RETRO 5x7 ARCADE BITMAP FONT
// ============================================================================
static const uint8_t* GetGlyph(char c) {
    static const uint8_t GLYPH_BLANK[7] = { 0 };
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
    case '<': { static const uint8_t g[7] = { 0x02, 0x04, 0x08, 0x10, 0x08, 0x04, 0x02 }; return g; }
    case '>': { static const uint8_t g[7] = { 0x08, 0x04, 0x02, 0x01, 0x02, 0x04, 0x08 }; return g; }
    case '-': { static const uint8_t g[7] = { 0x00, 0x00, 0x00, 0x1F, 0x00, 0x00, 0x00 }; return g; }
    case ':': { static const uint8_t g[7] = { 0x00, 0x0C, 0x0C, 0x00, 0x0C, 0x0C, 0x00 }; return g; }
    case '!': { static const uint8_t g[7] = { 0x04, 0x04, 0x04, 0x04, 0x04, 0x00, 0x04 }; return g; }
    case '*': { static const uint8_t g[7] = { 0x00, 0x15, 0x0E, 0x1F, 0x0E, 0x15, 0x00 }; return g; }
    case '+': { static const uint8_t g[7] = { 0x00, 0x04, 0x04, 0x1F, 0x04, 0x04, 0x00 }; return g; }
    case '/': { static const uint8_t g[7] = { 0x01, 0x02, 0x04, 0x08, 0x10, 0x00, 0x00 }; return g; }
    case '.': { static const uint8_t g[7] = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x0C, 0x0C }; return g; }
    default:  return GLYPH_BLANK;
    }
}

// ============================================================================
// SPRITE DEFINITIONS (Pixel-accurate base geometry masks)
// ============================================================================

// 1. Squid (Row 0, 8x8)
static const uint8_t SPRITE_SQUID[2][8] = {
    { 0x18, 0x3C, 0x7E, 0xDB, 0xFF, 0x24, 0x5A, 0xA5 }, // Frame 0
    { 0x18, 0x3C, 0x7E, 0xDB, 0xFF, 0x42, 0x24, 0x18 }  // Frame 1
};

// 2. Crab (Rows 1 & 2, 11x8)
static const uint16_t SPRITE_CRAB[2][8] = {
    { 0x104, 0x088, 0x1FC, 0x376, 0x7FF, 0x5FD, 0x505, 0x0D8 }, // Frame 0
    { 0x104, 0x489, 0x5FD, 0x777, 0x7FF, 0x3FE, 0x104, 0x202 }  // Frame 1
};

// 3. Octopus (Rows 3 & 4, 12x8)
static const uint16_t SPRITE_OCTOPUS[2][8] = {
    { 0x0F0, 0x7FE, 0xFFF, 0xE67, 0xFFF, 0x198, 0x36C, 0xC03 }, // Frame 0
    { 0x0F0, 0x7FE, 0xFFF, 0xE67, 0xFFF, 0x30C, 0x666, 0x30C }  // Frame 1
};

// 4. Player Cannon (15x8)
static const uint16_t SPRITE_PLAYER[8] = {
    0x0080, 0x01C0, 0x01C0, 0x3FFE, 0x7FFF, 0x7FFF, 0x7FFF, 0x7FFF
};

// 5. Player Explosion (15x8, 2 frames)
static const uint16_t SPRITE_PLAYER_EXP[2][8] = {
    { 0x0240, 0x1008, 0x2424, 0x0180, 0x4812, 0x1248, 0x2004, 0x0180 },
    { 0x0810, 0x0240, 0x4002, 0x1818, 0x2424, 0x0420, 0x1188, 0x0240 }
};

// 6. Alien Explosion (13x8)
static const uint16_t SPRITE_ALIEN_EXP[8] = {
    0x0440, 0x0220, 0x0110, 0x1008, 0x0810, 0x0220, 0x0440, 0x0000
};

// 7. Mystery Flying Saucer / UFO (16x7)
static const uint16_t SPRITE_UFO[7] = {
    0x07E0, 0x1FF8, 0x3FFC, 0x6DB6, 0xFFFF, 0x1CE8, 0x0820
};

// 8. Bunker initial mask: 22 wide x 16 high (1 = solid pixel, 0 = empty)
static const uint32_t BUNKER_TEMPLATE[16] = {
    0x000FF0, // row 0:  4 empty, 14 solid, 4 empty
    0x003FFC, // row 1:  2 empty, 18 solid, 2 empty
    0x007FFE, // row 2:  1 empty, 20 solid, 1 empty
    0x00FFFF, // row 3:  22 solid
    0x00FFFF, // row 4
    0x00FFFF, // row 5
    0x00FFFF, // row 6
    0x00FFFF, // row 7
    0x00FFFF, // row 8
    0x00FFFF, // row 9
    0x00FFFF, // row 10
    0x007E7E, // row 11: 7 solid, 8 arch cutout, 7 solid
    0x007E7E, // row 12
    0x007C3E, // row 13: 6 solid, 10 arch cutout, 6 solid
    0x00781E, // row 14: 5 solid, 12 arch cutout, 5 solid
    0x00781E  // row 15
};

// ============================================================================
// SIMULATION DATA STRUCTURES
// ============================================================================

struct SpaceStar {
    float x = 0;
    float y = 0;
    float speed = 0.2f;
    uint32_t color = COL_WHITE;
    int twinkleTimer = 0;
};

struct Bunker {
    int x = 0;
    int y = 0;
    uint8_t pixels[16][22]; // 1 = intact, 0 = destroyed
};

struct Bomb {
    float x = 0;
    float y = 0;
    float vy = 1.6f;
    int type = 0; // 0 = rolling, 1 = squiggly, 2 = plunger
    int animFrame = 0;
    bool active = false;
};

struct Alien {
    bool alive = true;
    int row = 0;    // 0..4
    int col = 0;    // 0..10
    int scoreVal = 10;
};

struct InvaderSparkle {
    float x, y;
    float vx, vy;
    int life;
    int maxLife;
    uint32_t color;
};

struct InvaderPopup {
    float x, y;
    int score;
    int timer;
    uint32_t color;
};

struct InvadersState {
    bool initialized = false;
    uint64_t lastTick = 0;

    int virtualW = 455;
    int virtualH = BASE_ARCADE_H;

    // Background Stars (Galaga / Space style)
    std::vector<SpaceStar> stars;

    // Aliens Swarm
    static constexpr int ROWS = 5;
    static constexpr int COLS = 11;
    Alien aliens[ROWS][COLS];
    int aliveCount = 55;

    float fleetX = 60.0f;
    float fleetY = 56.0f;
    float fleetDir = 1.0f; // +1 right, -1 left
    int animStep = 0;
    int stepTimer = 0;
    int stepInterval = 28; // Accelerates as aliens are destroyed

    // Player Cannon
    float playerX = 200.0f;
    float playerTargetX = 200.0f;
    bool playerAlive = true;
    int playerExplodeTimer = 0;
    int lives = 3;

    // Projectiles
    bool laserActive = false;
    float laserX = 0;
    float laserY = 0;

    std::vector<Bomb> bombs;
    int bombTimer = 0;

    // Bunkers (4 shields)
    Bunker bunkers[4];

    // Mystery UFO
    bool ufoActive = false;
    float ufoX = 0;
    float ufoY = 36;
    float ufoSpeed = 1.0f;
    int ufoSpawnTimer = 0;
    int ufoScoreDisplay = 0;
    int ufoScoreTimer = 0;
    float ufoScoreX = 0;

    // Splats / Explosions
    int alienExplodeX = -1;
    int alienExplodeY = -1;
    int alienExplodeTimer = 0;

    // Particle Sparkles & Floating Score Popups (Snake & Tetris style)
    std::vector<InvaderSparkle> sparkles;
    std::vector<InvaderPopup> popups;

    // Score & Wave
    int score = 0;
    int highScore = 1880;
    int wave = 1;
    int gameOverTimer = 0;
    int waveClearTimer = 0;

    // Internal Dynamic Framebuffer
    std::vector<uint32_t> fb;
};

// ============================================================================
// BITMAP DRAWING HELPERS
// ============================================================================

static inline void PutPixel(InvadersState& s, int x, int y, uint32_t color) {
    if (x >= 0 && x < s.virtualW && y >= 0 && y < s.virtualH) {
        s.fb[y * s.virtualW + x] = color;
    }
}

static void DrawChar(InvadersState& s, int x, int y, char c, uint32_t color) {
    const uint8_t* glyph = GetGlyph(c);
    for (int r = 0; r < 7; ++r) {
        uint8_t rowBits = glyph[r];
        for (int col = 0; col < 5; ++col) {
            if ((rowBits >> (4 - col)) & 1) {
                PutPixel(s, x + col, y + r, color);
            }
        }
    }
}

static void DrawText(InvadersState& s, int x, int y, const char* str, uint32_t color) {
    int curX = x;
    while (*str) {
        DrawChar(s, curX, y, *str, color);
        curX += 6;
        str++;
    }
}

static void DrawHLine(InvadersState& s, int x1, int x2, int y, uint32_t color) {
    if (y < 0 || y >= s.virtualH) return;
    int start = (std::max)(0, (std::min)(x1, x2));
    int end   = (std::min)(s.virtualW - 1, (std::max)(x1, x2));
    for (int x = start; x <= end; ++x) {
        s.fb[y * s.virtualW + x] = color;
    }
}

static void DrawVLine(InvadersState& s, int x, int y1, int y2, uint32_t color) {
    if (x < 0 || x >= s.virtualW) return;
    int start = (std::max)(0, (std::min)(y1, y2));
    int end   = (std::min)(s.virtualH - 1, (std::max)(y1, y2));
    for (int y = start; y <= end; ++y) {
        s.fb[y * s.virtualW + x] = color;
    }
}

// Double-Line Neon Arcade Borders (Snake & Tetris styling)
static void DrawInvadersBorder(InvadersState& s) {
    int x1 = 8;
    int y1 = 26;
    int x2 = s.virtualW - 9;
    int y2 = 236;

    // Outer double-line border (deep metallic blue)
    DrawHLine(s, x1 + 2, x2 - 2, y1, COL_BORDER_OUTER);
    DrawHLine(s, x1 + 2, x2 - 2, y2, COL_BORDER_OUTER);
    DrawVLine(s, x1, y1 + 2, y2 - 2, COL_BORDER_OUTER);
    DrawVLine(s, x2, y1 + 2, y2 - 2, COL_BORDER_OUTER);
    PutPixel(s, x1 + 1, y1 + 1, COL_BORDER_OUTER);
    PutPixel(s, x2 - 1, y1 + 1, COL_BORDER_OUTER);
    PutPixel(s, x1 + 1, y2 - 1, COL_BORDER_OUTER);
    PutPixel(s, x2 - 1, y2 - 1, COL_BORDER_OUTER);

    // Inner bright neon border (electric cyan)
    int ix1 = x1 + 2;
    int iy1 = y1 + 2;
    int ix2 = x2 - 2;
    int iy2 = y2 - 2;
    DrawHLine(s, ix1 + 1, ix2 - 1, iy1, COL_BORDER_INNER);
    DrawHLine(s, ix1 + 1, ix2 - 1, iy2, COL_BORDER_INNER);
    DrawVLine(s, ix1, iy1 + 1, iy2 - 1, COL_BORDER_INNER);
    DrawVLine(s, ix2, iy1 + 1, iy2 - 1, COL_BORDER_INNER);
}

// Carve a circular explosion crater into a bunker
static void DamageBunker(Bunker& b, int hitX, int hitY, int radius) {
    int localX = hitX - b.x;
    int localY = hitY - b.y;

    for (int dy = -radius; dy <= radius; ++dy) {
        for (int dx = -radius; dx <= radius; ++dx) {
            if (dx * dx + dy * dy <= radius * radius + 1) {
                int px = localX + dx;
                int py = localY + dy;
                if (px >= 0 && px < 22 && py >= 0 && py < 16) {
                    b.pixels[py][px] = 0;
                }
            }
        }
    }
}

// Reset 4 bunkers to pristine condition
static void ResetBunkers(InvadersState& s) {
    const int bunkerCount = 4;
    const int bunkerWidth = 22;
    const int bunkerY = 194;
    const int totalBunkersW = bunkerCount * bunkerWidth;
    const int spacing = (s.virtualW - totalBunkersW) / (bunkerCount + 1);

    for (int i = 0; i < bunkerCount; ++i) {
        s.bunkers[i].x = spacing + i * (bunkerWidth + spacing);
        s.bunkers[i].y = bunkerY;
        for (int r = 0; r < 16; ++r) {
            uint32_t rowBits = BUNKER_TEMPLATE[r];
            for (int c = 0; c < 22; ++c) {
                s.bunkers[i].pixels[r][c] = ((rowBits >> (21 - c)) & 1) ? 1 : 0;
            }
        }
    }
}

// Initialize twinkling background starfield
static void InitStars(InvadersState& s) {
    s.stars.clear();
    int count = s.virtualW / 6; // ~70-90 stars
    static const uint32_t starPalette[] = {
        0xFFFFFFFF, 0xFF80D8FF, 0xFFFFE082, 0xFFFF80AB, 0xFFB9F6CA
    };
    for (int i = 0; i < count; ++i) {
        SpaceStar st;
        st.x = (float)(Rand() % s.virtualW);
        st.y = (float)(Rand() % s.virtualH);
        st.speed = 0.15f + ((Rand() % 100) / 350.0f);
        st.color = starPalette[Rand() % 5];
        st.twinkleTimer = Rand() % 60;
        s.stars.push_back(st);
    }
}

// Reset alien fleet for new wave
static void ResetFleet(InvadersState& s, bool fullReset) {
    s.aliveCount = 55;
    const float fleetTotalW = (InvadersState::COLS - 1) * 16.0f + 12.0f;
    s.fleetX = (std::max)(20.0f, (s.virtualW - fleetTotalW) * 0.5f);
    s.fleetY = (float)(52 + ((s.wave - 1) % 4) * 6);
    s.fleetDir = 1.0f;
    s.animStep = 0;
    s.stepTimer = 0;
    s.stepInterval = (std::max)(6, 26 - (s.wave - 1) * 3);

    for (int r = 0; r < InvadersState::ROWS; ++r) {
        for (int c = 0; c < InvadersState::COLS; ++c) {
            s.aliens[r][c].alive = true;
            s.aliens[r][c].row = r;
            s.aliens[r][c].col = c;
            if (r == 0) s.aliens[r][c].scoreVal = 30;      // Squid
            else if (r <= 2) s.aliens[r][c].scoreVal = 20; // Crab
            else s.aliens[r][c].scoreVal = 10;            // Octopus
        }
    }

    s.bombs.clear();
    s.laserActive = false;
    s.ufoActive = false;
    s.ufoSpawnTimer = Rand() % 300 + 200;
    s.sparkles.clear();
    s.popups.clear();

    if (fullReset) {
        s.playerX = s.virtualW * 0.5f - 7.0f;
        s.playerTargetX = s.playerX;
        s.playerAlive = true;
        s.playerExplodeTimer = 0;
        s.lives = 3;
        s.score = 0;
        s.wave = 1;
        s.gameOverTimer = 0;
        s.waveClearTimer = 0;
        ResetBunkers(s);
    }
}

static void ResetGame(InvadersState& s) {
    InitStars(s);
    ResetFleet(s, true);
}

// ============================================================================
// RICH MULTI-TONE SPRITE TEXTURE RENDERERS
// ============================================================================

// 1. Squid (Row 0, 8x8): Electric Magenta with luminous crest & cyan cyber-eyes
static void DrawSquid(InvadersState& s, int ax, int ay, int animStep) {
    const uint8_t* sprite = SPRITE_SQUID[animStep];
    for (int dy = 0; dy < 8; ++dy) {
        uint8_t rowBits = sprite[dy];
        for (int dx = 0; dx < 8; ++dx) {
            if ((rowBits >> (7 - dx)) & 1) {
                uint32_t col;
                if (dy <= 1) {
                    col = (dx >= 2 && dx <= 5) ? 0xFFFF80AB : 0xFFE040FB;
                } else if (dy == 2) {
                    col = (dx == 3 || dx == 4) ? 0xFFFF80AB : 0xFFE040FB;
                } else if (dy == 3) {
                    col = 0xFFD500F9;
                } else if (dy == 4) {
                    col = (dx >= 2 && dx <= 5) ? 0xFFFF4081 : 0xFFD500F9;
                } else {
                    col = (dy == 7) ? 0xFFFF4081 : 0xFFAA00FF;
                }
                PutPixel(s, ax + dx + 2, ay + dy, col);
            } else if (dy == 3 && (dx == 2 || dx == 5)) {
                // Piercing glowing cyan cyber-eyes in eye sockets!
                PutPixel(s, ax + dx + 2, ay + dy, 0xFF00E5FF);
            }
        }
    }
}

// 2. Crab (Rows 1 & 2, 11x8): Ice Cyan with carapace highlight & glowing crimson eyes
static void DrawCrab(InvadersState& s, int ax, int ay, int animStep) {
    const uint16_t* sprite = SPRITE_CRAB[animStep];
    for (int dy = 0; dy < 8; ++dy) {
        uint16_t rowBits = sprite[dy];
        for (int dx = 0; dx < 11; ++dx) {
            if ((rowBits >> (10 - dx)) & 1) {
                uint32_t col;
                if (dy <= 1) {
                    col = (dy == 0) ? 0xFFFFFFFF : 0xFF18FFFF;
                } else if (dy == 2) {
                    col = (dx >= 3 && dx <= 7) ? 0xFFE0F7FA : 0xFF00E5FF;
                } else if (dy == 3) {
                    col = 0xFF00E5FF;
                } else if (dy == 4) {
                    col = (dx >= 3 && dx <= 7) ? 0xFFE0F7FA : 0xFF00E5FF;
                } else if (dy == 5) {
                    col = 0xFF00B8D4;
                } else {
                    col = (dx == 0 || dx == 10 || dy == 7) ? 0xFF00E5FF : 0xFF0091EA;
                }
                PutPixel(s, ax + dx + 1, ay + dy, col);
            } else if (dy == 3 && (dx == 3 || dx == 7)) {
                // Piercing glowing crimson eyes!
                PutPixel(s, ax + dx + 1, ay + dy, 0xFFFF1744);
            }
        }
    }
}

// 3. Octopus (Rows 3 & 4, 12x8): Emerald Green with lime crest & amber eyes
static void DrawOctopus(InvadersState& s, int ax, int ay, int animStep) {
    const uint16_t* sprite = SPRITE_OCTOPUS[animStep];
    for (int dy = 0; dy < 8; ++dy) {
        uint16_t rowBits = sprite[dy];
        for (int dx = 0; dx < 12; ++dx) {
            if ((rowBits >> (11 - dx)) & 1) {
                uint32_t col;
                if (dy <= 1) {
                    col = (dx >= 4 && dx <= 7) ? 0xFF69F0AE : 0xFF00E676;
                } else if (dy == 2) {
                    col = (dx >= 3 && dx <= 8) ? 0xFF69F0AE : 0xFF00E676;
                } else if (dy == 3) {
                    col = 0xFF00E676;
                } else if (dy == 4) {
                    col = (dx >= 3 && dx <= 8) ? 0xFF00FF66 : 0xFF00C853;
                } else if (dy == 5) {
                    col = 0xFF00A844;
                } else {
                    col = (dy == 7) ? 0xFF00FF66 : 0xFF008833;
                }
                PutPixel(s, ax + dx, ay + dy, col);
            } else if (dy == 3 && (dx == 4 || dx == 7)) {
                // Piercing golden amber eyes!
                PutPixel(s, ax + dx, ay + dy, 0xFFFFD700);
            }
        }
    }
}

// 4. Mystery UFO Saucer (16x7): Metallic Ruby Hull with cockpit glass & glowing amber windows
static void DrawUFO(InvadersState& s, int ux, int uy) {
    for (int r = 0; r < 7; ++r) {
        uint16_t rowBits = SPRITE_UFO[r];
        for (int c = 0; c < 16; ++c) {
            if ((rowBits >> (15 - c)) & 1) {
                uint32_t col;
                if (r == 0) {
                    col = (c >= 6 && c <= 9) ? 0xFFFFFFFF : 0xFF80DEEA;
                } else if (r == 1) {
                    col = 0xFF00ACC1;
                } else if (r == 2) {
                    col = (c >= 4 && c <= 11) ? 0xFFFF5252 : 0xFFFF1744;
                } else if (r == 3) {
                    col = 0xFFFF1744;
                } else if (r == 4) {
                    col = 0xFFFF1744;
                } else if (r == 5) {
                    col = 0xFFB71C1C;
                } else {
                    col = 0xFF00E5FF; // Thruster plasma
                }
                PutPixel(s, ux + c, uy + r, col);
            } else if (r == 3 && (c == 3 || c == 6 || c == 9 || c == 12)) {
                // Glowing amber window portholes!
                PutPixel(s, ux + c, uy + r, 0xFFFFD700);
            }
        }
    }
}

// 5. Player Cannon (15x8): High-Tech Emerald Armor with chrome nozzle & cyan energy core
static void DrawPlayerCannon(InvadersState& s, int px, int py) {
    for (int r = 0; r < 8; ++r) {
        uint16_t rowBits = SPRITE_PLAYER[r];
        for (int c = 0; c < 15; ++c) {
            if ((rowBits >> (14 - c)) & 1) {
                uint32_t col;
                if (r == 0) {
                    col = 0xFFFFFFFF; // Polished chrome nozzle
                } else if (r <= 2) {
                    col = (c == 7) ? 0xFF00E5FF : 0xFF00E676; // Cyan energy coil & barrel
                } else if (r == 3) {
                    col = (c >= 5 && c <= 9) ? 0xFF69F0AE : 0xFF00E676; // Mantle ridge
                } else if (r <= 5) {
                    if (r == 4 && (c == 6 || c == 7 || c == 8)) col = 0xFF00E5FF; // Sensor visor slit
                    else if (r == 4) col = 0xFF00E676;
                    else col = 0xFF00C853;
                } else {
                    // Treads & chassis
                    if (r == 7 && (c == 1 || c == 4 || c == 10 || c == 13)) {
                        col = 0xFFB0BEC5; // Steel tread rollers
                    } else {
                        col = 0xFF004D20;
                    }
                }
                PutPixel(s, px + c, py + r, col);
            }
        }
    }
}

// 6. Defensive Bunkers (22x16): High-tech composite armor plates with plasma burn craters
static void DrawBunkers(InvadersState& s) {
    for (const auto& b : s.bunkers) {
        for (int r = 0; r < 16; ++r) {
            for (int c = 0; c < 22; ++c) {
                if (b.pixels[r][c]) {
                    // Check if adjacent to damage crater
                    bool nearDamage = false;
                    if (r > 0 && !b.pixels[r - 1][c] && ((BUNKER_TEMPLATE[r - 1] >> (21 - c)) & 1)) nearDamage = true;
                    if (r < 15 && !b.pixels[r + 1][c] && ((BUNKER_TEMPLATE[r + 1] >> (21 - c)) & 1)) nearDamage = true;
                    if (c > 0 && !b.pixels[r][c - 1] && ((BUNKER_TEMPLATE[r] >> (21 - (c - 1))) & 1)) nearDamage = true;
                    if (c < 21 && !b.pixels[r][c + 1] && ((BUNKER_TEMPLATE[r] >> (21 - (c + 1))) & 1)) nearDamage = true;

                    uint32_t col;
                    if (nearDamage) {
                        col = ((c + r) % 2 == 0) ? 0xFFFF9100 : 0xFFFF5722; // Molten plasma scorch
                    } else if (r == 0 || c == 0 || c == 21) {
                        col = 0xFF00FF66; // Outer neon shield rim
                    } else if ((c + r) % 4 == 0) {
                        col = 0xFF69F0AE; // Micro-plate bevel highlight
                    } else if ((c * r) % 3 == 0) {
                        col = 0xFF00C853; // High-density composite plate
                    } else {
                        col = 0xFF00A844;
                    }
                    PutPixel(s, b.x + c, b.y + r, col);
                }
            }
        }
    }
}

// 7. Player High-Energy Laser Beam
static void DrawLaser(InvadersState& s, int lx, int ly) {
    PutPixel(s, lx - 1, ly,     0xFF00E5FF);
    PutPixel(s, lx,     ly,     0xFFFFFFFF);
    PutPixel(s, lx + 1, ly,     0xFF00E5FF);

    PutPixel(s, lx - 1, ly + 1, 0xFF00E5FF);
    PutPixel(s, lx,     ly + 1, 0xFFFFFFFF);
    PutPixel(s, lx + 1, ly + 1, 0xFF00E5FF);

    PutPixel(s, lx,     ly + 2, 0xFFFFFFFF);
    PutPixel(s, lx,     ly + 3, 0xFFFFFFFF);
    PutPixel(s, lx,     ly + 4, 0xFF00E5FF);
}

// 8. Alien Bombs (Electric Lightning & Fiery Plasma)
static void DrawBombs(InvadersState& s) {
    for (const auto& b : s.bombs) {
        int bx = (int)b.x;
        int by = (int)b.y;
        if (b.type == 0) {
            // Rolling lightning bomb (Electric yellow & white)
            int offset = (b.animFrame % 2 == 0) ? 0 : 1;
            PutPixel(s, bx - offset, by,     0xFFFFFFFF);
            PutPixel(s, bx + offset, by + 1, 0xFFFFEA00);
            PutPixel(s, bx - offset, by + 2, 0xFFFFD700);
            PutPixel(s, bx + offset, by + 3, 0xFFFF9100);
        } else {
            // Plunger plasma bomb (Crimson & Orange)
            PutPixel(s, bx,     by,     0xFFFFFFFF);
            PutPixel(s, bx,     by + 1, 0xFFFF5252);
            PutPixel(s, bx,     by + 2, 0xFFFF1744);
            PutPixel(s, bx - 1, by + 3, 0xFFFF9100);
            PutPixel(s, bx + 1, by + 3, 0xFFFF9100);
        }
    }
}

// ============================================================================
// SIMULATION & AI AUTOPILOT
// ============================================================================

static void UpdatePlayerAI(InvadersState& s) {
    if (!s.playerAlive) return;

    // 1. Threat Detection: Incoming alien bombs
    float dangerBombX = -1.0f;
    float closestDist = 9999.0f;
    for (const auto& b : s.bombs) {
        if (b.y > 150.0f && b.y < 222.0f) {
            float dist = fabsf(b.x - (s.playerX + 7.5f));
            if (dist < 22.0f && (222.0f - b.y) < closestDist) {
                closestDist = 222.0f - b.y;
                dangerBombX = b.x;
            }
        }
    }

    // 2. Decide movement
    if (dangerBombX >= 0.0f) {
        if (s.playerX + 7.5f < dangerBombX) {
            s.playerTargetX = dangerBombX - 22.0f;
        } else {
            s.playerTargetX = dangerBombX + 22.0f;
        }
    } else {
        // Target high-priority UFO or lowest alien
        if (s.ufoActive) {
            s.playerTargetX = s.ufoX;
        } else {
            int bestCol = -1;
            int lowestRow = -1;
            for (int c = 0; c < InvadersState::COLS; ++c) {
                for (int r = InvadersState::ROWS - 1; r >= 0; --r) {
                    if (s.aliens[r][c].alive) {
                        if (r > lowestRow) {
                            lowestRow = r;
                            bestCol = c;
                        }
                        break;
                    }
                }
            }
            if (bestCol >= 0) {
                s.playerTargetX = s.fleetX + bestCol * 16.0f;
            }
        }
    }

    // Clamp player bounds
    const float minX = 14.0f;
    const float maxX = (float)(s.virtualW - 30);
    if (s.playerTargetX < minX) s.playerTargetX = minX;
    if (s.playerTargetX > maxX) s.playerTargetX = maxX;

    // Smooth movement
    float dx = s.playerTargetX - s.playerX;
    float speed = 2.4f;
    if (fabsf(dx) <= speed) {
        s.playerX = s.playerTargetX;
    } else {
        s.playerX += (dx > 0 ? 1.0f : -1.0f) * speed;
    }

    // 3. Autonomous Firing
    if (!s.laserActive) {
        bool alignAlien = false;
        for (int c = 0; c < InvadersState::COLS; ++c) {
            float colX = s.fleetX + c * 16.0f + 6.0f;
            if (fabsf((s.playerX + 7.0f) - colX) < 8.0f) {
                for (int r = 0; r < InvadersState::ROWS; ++r) {
                    if (s.aliens[r][c].alive) {
                        alignAlien = true;
                        break;
                    }
                }
                if (alignAlien) break;
            }
        }

        bool alignUFO = (s.ufoActive && fabsf((s.playerX + 7.0f) - (s.ufoX + 8.0f)) < 12.0f);

        if (alignAlien || alignUFO || (Rand() % 40 == 0)) {
            s.laserActive = true;
            s.laserX = s.playerX + 7.0f;
            s.laserY = 212.0f;
        }
    }
}

static void UpdateSpaceInvaders(InvadersState& s) {
    // 1. Victory / Game Over Pause Timers
    if (s.waveClearTimer > 0) {
        s.waveClearTimer--;
        if (s.waveClearTimer == 0) {
            s.wave++;
            ResetFleet(s, false);
        }
        return;
    }

    if (s.gameOverTimer > 0) {
        s.gameOverTimer--;
        if (s.gameOverTimer == 0) {
            ResetGame(s);
        }
        return;
    }

    // 2. Handle Player Death explosion
    if (!s.playerAlive) {
        s.playerExplodeTimer--;
        if (s.playerExplodeTimer <= 0) {
            s.lives--;
            if (s.lives <= 0) {
                s.gameOverTimer = 100;
            } else {
                s.playerAlive = true;
                s.playerX = s.virtualW * 0.5f - 7.0f;
                s.playerTargetX = s.playerX;
                s.bombs.clear();
            }
        }
        return;
    }

    // 3. Update Autopilot AI
    UpdatePlayerAI(s);

    // 4. Update Player Laser
    if (s.laserActive) {
        s.laserY -= 4.2f;

        // Check Bunker Collision with Player Laser
        for (auto& b : s.bunkers) {
            if (s.laserX >= b.x && s.laserX < b.x + 22 && s.laserY >= b.y && s.laserY < b.y + 16) {
                int bx = (int)(s.laserX - b.x);
                int by = (int)(s.laserY - b.y);
                if (bx >= 0 && bx < 22 && by >= 0 && by < 16 && b.pixels[by][bx]) {
                    DamageBunker(b, (int)s.laserX, (int)s.laserY, 2);
                    s.laserActive = false;
                    break;
                }
            }
        }

        // Check Alien Hit
        if (s.laserActive) {
            for (int r = 0; r < InvadersState::ROWS; ++r) {
                for (int c = 0; c < InvadersState::COLS; ++c) {
                    if (s.aliens[r][c].alive) {
                        float ax = s.fleetX + c * 16.0f;
                        float ay = s.fleetY + r * 14.0f;
                        if (s.laserX >= ax && s.laserX <= ax + 12.0f &&
                            s.laserY >= ay && s.laserY <= ay + 8.0f) {
                            // Alien Destroyed!
                            s.aliens[r][c].alive = false;
                            s.aliveCount--;
                            s.score += s.aliens[r][c].scoreVal;
                            if (s.score > s.highScore) s.highScore = s.score;

                            s.alienExplodeX = (int)ax;
                            s.alienExplodeY = (int)ay;
                            s.alienExplodeTimer = 6;
                            s.laserActive = false;

                            // Radial particle explosion (matching alien theme)
                            uint32_t pCol = (r == 0) ? COL_MAGENTA : ((r <= 2) ? COL_CYAN_NEON : COL_GREEN_EMERALD);
                            for (int p = 0; p < 8; ++p) {
                                float angle = (float)p * (6.2831853f / 8.0f);
                                float speed = 0.8f + (float)(Rand() % 100) / 100.0f * 1.5f;
                                s.sparkles.push_back({
                                    ax + 6.0f, ay + 4.0f,
                                    cosf(angle) * speed, sinf(angle) * speed,
                                    0, 16 + Rand() % 8,
                                    (p % 2 == 0) ? pCol : COL_WHITE
                                });
                            }

                            // Floating score popup (+10, +20, +30)
                            s.popups.push_back({
                                ax, ay - 2.0f,
                                s.aliens[r][c].scoreVal, 0,
                                pCol
                            });

                            s.stepInterval = (std::max)(1, (s.aliveCount * 26) / 55 + 2);
                            break;
                        }
                    }
                }
                if (!s.laserActive) break;
            }
        }

        // Check UFO Hit
        if (s.laserActive && s.ufoActive) {
            if (s.laserX >= s.ufoX && s.laserX <= s.ufoX + 16.0f &&
                s.laserY >= s.ufoY && s.laserY <= s.ufoY + 7.0f) {
                static const int ufoScores[] = { 50, 100, 150, 300 };
                int award = ufoScores[Rand() % 4];
                s.score += award;
                if (s.score > s.highScore) s.highScore = s.score;

                s.ufoActive = false;
                s.laserActive = false;
                s.ufoScoreDisplay = award;
                s.ufoScoreTimer = 35;
                s.ufoScoreX = s.ufoX;
                s.ufoSpawnTimer = Rand() % 400 + 300;

                // Golden starburst explosion!
                for (int p = 0; p < 14; ++p) {
                    float angle = (float)p * (6.2831853f / 14.0f);
                    float speed = 1.0f + (float)(Rand() % 100) / 100.0f * 2.0f;
                    s.sparkles.push_back({
                        s.ufoX + 8.0f, s.ufoY + 4.0f,
                        cosf(angle) * speed, sinf(angle) * speed,
                        0, 22 + Rand() % 10,
                        (p % 3 == 0) ? COL_GOLD : ((p % 3 == 1) ? COL_CRIMSON : COL_WHITE)
                    });
                }
                s.popups.push_back({
                    s.ufoX, s.ufoY - 2.0f,
                    award, 0,
                    COL_GOLD
                });
            }
        }

        // Offscreen top
        if (s.laserY < 30.0f) {
            s.laserActive = false;
        }
    }

    // 5. Update Alien Fleet March
    s.stepTimer++;
    if (s.stepTimer >= s.stepInterval) {
        s.stepTimer = 0;
        s.animStep = 1 - s.animStep;

        float minAlienX = 9999.0f;
        float maxAlienX = -9999.0f;
        float maxAlienY = 0.0f;

        for (int r = 0; r < InvadersState::ROWS; ++r) {
            for (int c = 0; c < InvadersState::COLS; ++c) {
                if (s.aliens[r][c].alive) {
                    float ax = s.fleetX + c * 16.0f;
                    float ay = s.fleetY + r * 14.0f;
                    if (ax < minAlienX) minAlienX = ax;
                    if (ax + 12.0f > maxAlienX) maxAlienX = ax + 12.0f;
                    if (ay + 8.0f > maxAlienY) maxAlienY = ay + 8.0f;
                }
            }
        }

        if (s.aliveCount == 0) {
            s.waveClearTimer = 60;
            return;
        }

        const float rightBoundary = (float)(s.virtualW - 20);
        const float leftBoundary  = 20.0f;
        if ((s.fleetDir > 0 && maxAlienX >= rightBoundary) || (s.fleetDir < 0 && minAlienX <= leftBoundary)) {
            s.fleetDir = -s.fleetDir;
            s.fleetY += 8.0f;

            if (maxAlienY >= 200.0f) {
                s.playerAlive = false;
                s.playerExplodeTimer = 40;
                s.lives = 0;
                s.gameOverTimer = 100;
                return;
            }
        } else {
            s.fleetX += s.fleetDir * 2.5f;
        }
    }

    // 6. Alien Bomb Dropping
    s.bombTimer++;
    if (s.bombTimer >= 20 && s.bombs.size() < 5) {
        s.bombTimer = 0;
        std::vector<int> aliveCols;
        for (int c = 0; c < InvadersState::COLS; ++c) {
            for (int r = 0; r < InvadersState::ROWS; ++r) {
                if (s.aliens[r][c].alive) {
                    aliveCols.push_back(c);
                    break;
                }
            }
        }

        if (!aliveCols.empty()) {
            int pickCol = aliveCols[Rand() % aliveCols.size()];
            for (int r = InvadersState::ROWS - 1; r >= 0; --r) {
                if (s.aliens[r][pickCol].alive) {
                    Bomb b;
                    b.x = s.fleetX + pickCol * 16.0f + 5.0f;
                    b.y = s.fleetY + r * 14.0f + 8.0f;
                    b.vy = 1.6f + (s.wave - 1) * 0.15f;
                    b.type = Rand() % 2;
                    b.active = true;
                    s.bombs.push_back(b);
                    break;
                }
            }
        }
    }

    // 7. Update Alien Bombs
    for (size_t i = 0; i < s.bombs.size(); ) {
        Bomb& b = s.bombs[i];
        b.y += b.vy;
        b.animFrame = (b.animFrame + 1) % 4;

        bool destroyed = false;

        // Check Bunker Collision with Alien Bomb
        for (auto& bk : s.bunkers) {
            if (b.x >= bk.x && b.x < bk.x + 22 && b.y >= bk.y && b.y < bk.y + 16) {
                int bx = (int)(b.x - bk.x);
                int by = (int)(b.y - bk.y);
                if (bx >= 0 && bx < 22 && by >= 0 && by < 16 && bk.pixels[by][bx]) {
                    DamageBunker(bk, (int)b.x, (int)b.y, 3);
                    destroyed = true;
                    break;
                }
            }
        }

        // Check Player Collision
        if (!destroyed && s.playerAlive) {
            if (b.x >= s.playerX && b.x <= s.playerX + 15.0f &&
                b.y >= 216.0f && b.y <= 224.0f) {
                s.playerAlive = false;
                s.playerExplodeTimer = 50;
                destroyed = true;
            }
        }

        // Ground collision
        if (!destroyed && b.y >= 234.0f) {
            destroyed = true;
        }

        if (destroyed) {
            s.bombs.erase(s.bombs.begin() + i);
        } else {
            ++i;
        }
    }

    // 8. Update Mystery Flying Saucer (UFO)
    if (!s.ufoActive) {
        s.ufoSpawnTimer--;
        if (s.ufoSpawnTimer <= 0) {
            s.ufoActive = true;
            s.ufoSpeed = (Rand() % 2 == 0) ? 1.0f : -1.0f;
            s.ufoX = (s.ufoSpeed > 0) ? -16.0f : (float)s.virtualW;
            s.ufoY = 32.0f;
        }
    } else {
        s.ufoX += s.ufoSpeed;
        if (s.ufoSpeed > 0 && s.ufoX > (float)s.virtualW) {
            s.ufoActive = false;
            s.ufoSpawnTimer = Rand() % 400 + 300;
        } else if (s.ufoSpeed < 0 && s.ufoX < -20.0f) {
            s.ufoActive = false;
            s.ufoSpawnTimer = Rand() % 400 + 300;
        }
    }

    if (s.ufoScoreTimer > 0) s.ufoScoreTimer--;
    if (s.alienExplodeTimer > 0) s.alienExplodeTimer--;

    // 9. Update Particle Sparkles & Floating Popups
    for (size_t i = 0; i < s.sparkles.size(); ) {
        s.sparkles[i].x += s.sparkles[i].vx;
        s.sparkles[i].y += s.sparkles[i].vy;
        s.sparkles[i].life++;
        if (s.sparkles[i].life >= s.sparkles[i].maxLife) {
            s.sparkles.erase(s.sparkles.begin() + i);
        } else {
            ++i;
        }
    }
    for (size_t i = 0; i < s.popups.size(); ) {
        s.popups[i].y -= 0.35f;
        s.popups[i].timer++;
        if (s.popups[i].timer >= 32) {
            s.popups.erase(s.popups.begin() + i);
        } else {
            ++i;
        }
    }
}

// ============================================================================
// COMPLETE ARCADE FRAME RENDERING
// ============================================================================

static void RenderArcadeFrame(InvadersState& s) {
    // 1. Clear Framebuffer to Obsidian Black
    std::fill(s.fb.begin(), s.fb.end(), COL_BLACK);

    // 2. Playfield Arena Double-Line Neon Borders
    DrawInvadersBorder(s);

    // 3. Twinkling Deep Cosmic Starfield (Galaga style)
    for (auto& st : s.stars) {
        st.y += st.speed;
        if (st.y >= (float)s.virtualH) {
            st.y = 0;
            st.x = (float)(Rand() % s.virtualW);
        }
        st.twinkleTimer = (st.twinkleTimer + 1) % 60;
        uint32_t col = (st.twinkleTimer < 10) ? (st.color & 0xFF7F7F7F) : st.color;
        PutPixel(s, (int)st.x, (int)st.y, col);
    }

    // 4. Mystery UFO
    if (s.ufoActive) {
        DrawUFO(s, (int)s.ufoX, (int)s.ufoY);
    } else if (s.ufoScoreTimer > 0) {
        char ufoBuf[8];
        snprintf(ufoBuf, sizeof(ufoBuf), "%d", s.ufoScoreDisplay);
        DrawText(s, (int)s.ufoScoreX, (int)s.ufoY, ufoBuf, COL_GOLD);
    }

    // 5. Alien Invaders Grid with Rich Multi-Tone Textures
    for (int r = 0; r < InvadersState::ROWS; ++r) {
        for (int c = 0; c < InvadersState::COLS; ++c) {
            if (s.aliens[r][c].alive) {
                int ax = (int)(s.fleetX + c * 16.0f);
                int ay = (int)(s.fleetY + r * 14.0f);

                if (r == 0) {
                    DrawSquid(s, ax, ay, s.animStep);
                } else if (r <= 2) {
                    DrawCrab(s, ax, ay, s.animStep);
                } else {
                    DrawOctopus(s, ax, ay, s.animStep);
                }
            }
        }
    }

    // Alien Death Splat
    if (s.alienExplodeTimer > 0) {
        for (int dy = 0; dy < 8; ++dy) {
            uint16_t rowBits = SPRITE_ALIEN_EXP[dy];
            for (int dx = 0; dx < 13; ++dx) {
                if ((rowBits >> (12 - dx)) & 1) {
                    PutPixel(s, s.alienExplodeX + dx, s.alienExplodeY + dy, COL_WHITE);
                }
            }
        }
    }

    // 6. Defensive Bunkers (High-Tech Composite Armor Plates)
    DrawBunkers(s);

    // 7. Player Cannon (Rich Emerald Armor) or Explosion
    if (s.playerAlive) {
        DrawPlayerCannon(s, (int)s.playerX, 216);
    } else if (s.playerExplodeTimer > 0) {
        int px = (int)s.playerX;
        int py = 216;
        int frame = (s.playerExplodeTimer / 6) % 2;
        const uint16_t* sprite = SPRITE_PLAYER_EXP[frame];
        for (int r = 0; r < 8; ++r) {
            uint16_t rowBits = sprite[r];
            for (int c = 0; c < 15; ++c) {
                if ((rowBits >> (14 - c)) & 1) {
                    uint32_t col = (c % 2 == 0) ? COL_CRIMSON : COL_GOLD;
                    PutPixel(s, px + c, py + r, col);
                }
            }
        }
    }

    // 8. Player High-Energy Laser Beam
    if (s.laserActive) {
        DrawLaser(s, (int)s.laserX, (int)s.laserY);
    }

    // 9. Alien Bombs
    DrawBombs(s);

    // 10. Particle Sparkles
    for (const auto& sp : s.sparkles) {
        PutPixel(s, (int)sp.x, (int)sp.y, sp.color);
    }

    // 11. Floating Score Popups (+10, +20, +30, +100, +300)
    for (const auto& pop : s.popups) {
        char buf[16];
        snprintf(buf, sizeof(buf), "+%d", pop.score);
        DrawText(s, (int)pop.x, (int)pop.y, buf, pop.color);
    }

    // 12. Top HUD (Snake & Tetris styling)
    int playLeft = 14;
    DrawText(s, playLeft, 4, "SCORE", COL_WHITE);
    char scoreBuf[16];
    snprintf(scoreBuf, sizeof(scoreBuf), "%06d", s.score);
    DrawText(s, playLeft, 13, scoreBuf, COL_WHITE);

    int midX = s.virtualW / 2;
    DrawText(s, midX - 27, 4, "HIGH SCORE", COL_CYAN_NEON);
    char highBuf[16];
    snprintf(highBuf, sizeof(highBuf), "%06d", s.highScore);
    DrawText(s, midX - 18, 13, highBuf, COL_GOLD);

    DrawText(s, s.virtualW - playLeft - 30, 4, "FLEET", COL_GRAY_LIGHT);
    char fleetBuf[16];
    snprintf(fleetBuf, sizeof(fleetBuf), "%02d/55", s.aliveCount);
    int fleetW = (int)strlen(fleetBuf) * 6;
    DrawText(s, s.virtualW - playLeft - fleetW, 13, fleetBuf, COL_GREEN_LIME);

    // 13. Bottom Status Bar & Ground Baseline
    DrawHLine(s, 0, s.virtualW - 1, 238, COL_GREEN_DARK);

    // Mini Cannon Icons for Remaining Lives
    for (int l = 0; l < (std::min)(5, s.lives - 1); ++l) {
        DrawPlayerCannon(s, 20 + l * 18, 242);
    }

    // Round / Wave indicator in center
    char roundBuf[16];
    snprintf(roundBuf, sizeof(roundBuf), "WAVE %02d", s.wave);
    DrawText(s, midX - 21, 244, roundBuf, COL_WHITE);

    // Defense Sector tag on right
    DrawText(s, s.virtualW - 68, 244, "SECTOR 01", COL_GRAY_LIGHT);

    // 14. Game State Banners
    if (s.gameOverTimer > 0) {
        DrawText(s, s.virtualW / 2 - 27, 110, "GAME OVER", COL_RED);
    } else if (s.waveClearTimer > 0) {
        DrawText(s, s.virtualW / 2 - 36, 110, "STAGE CLEAR!", COL_GOLD);
    }
}

// ============================================================================
// MAIN SCREENSAVER ENTRY POINT
// ============================================================================

void RenderSpaceInvaders(const Frame& frame, ScreenData* data) {
    const int width = frame.width;
    const int height = frame.height;
    if (width <= 0 || height <= 0) return;

    auto& s = data->GetCustomState<InvadersState>(28);

    // Calculate virtual arcade resolution to match the display's exact aspect ratio
    int vH = BASE_ARCADE_H;
    int vW = (int)(256.0f * (float)width / (float)height);
    if (vW < MIN_ARCADE_W) vW = MIN_ARCADE_W;
    if (vW > MAX_ARCADE_W) vW = MAX_ARCADE_W;

    if (!s.initialized || s.virtualW != vW || s.fb.size() != (size_t)(vW * vH)) {
        s.virtualW = vW;
        s.virtualH = vH;
        s.fb.assign(vW * vH, COL_BLACK);
        ResetGame(s);
        s.lastTick = NowMs();
        s.initialized = true;
    }

    // Fixed-step simulation update (60 updates per second)
    uint64_t now = NowMs();
    uint64_t elapsed = now - s.lastTick;
    if (elapsed > 200) elapsed = 200;
    s.lastTick = now;

    int steps = (int)(elapsed / 16);
    if (steps < 1) steps = 1;
    if (steps > 4) steps = 4;

    for (int i = 0; i < steps; ++i) {
        UpdateSpaceInvaders(s);
    }

    // Render virtual arcade framebuffer
    RenderArcadeFrame(s);

    // Fullscreen Pixel-Perfect Stretched Blit
    PresentScaledPixels(frame, 0, 0, width, height, s.fb.data(), s.virtualW, s.virtualH);
}

} // namespace SpaceInvaders

// Register as Screensaver ID 28
REGISTER_SCREENSAVER(
    28,
    L"Space Invaders",
    "invaders",
    { "invaders", "space", "galaga", "spaceinvaders" },
    WRAP_FRAME(SpaceInvaders::RenderSpaceInvaders),
    {},
    true
);
