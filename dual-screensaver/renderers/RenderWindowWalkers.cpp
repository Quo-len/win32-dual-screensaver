#include "ScreensaverRegistry.h"
#include "ScreenData.h"
#include "Overlay.h"
#include "Clock.h"
#include "Random.h"
#include "ColorTheme.h"
#include "settings/WalkersSettings.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace {

constexpr int WALKERS_ID = 46;

enum class WalkerAction : uint8_t {
    Walk = 0,
    Fall,
    Sleep,
    Wave,
    Sit,
    Peek,  // stops at an edge, looks down with a '?', then jumps or turns back
    Climb, // hangs on a wall (wallIdx) and climbs to its top
};

struct Walker {
    float x = 0.0f;
    float y = 0.0f;
    float vx = 0.0f;
    float vy = 0.0f;
    int dir = 1;
    int platIdx = -1; // platform stood on, -1 while falling or climbing
    int wallIdx = -1; // wall climbed
    WalkerAction action = WalkerAction::Fall;
    float stateTimer = 0.0f;
    float waveCooldown = 0.0f;
    float animPhase = 0.0f;
    float puffTimer = 0.0f;
    uint8_t colorIdx = 0;
};

struct ZzzParticle {
    float x = 0.0f;
    float y = 0.0f;
    float vy = 0.0f;
    float age = 0.0f;
    float life = 1.4f;
    char ch = 'z';
    uint8_t colorIdx = 0;
};

// Something to climb: a window side (climbable from outside the window only, with the
// window's top edge waiting at the top) or a line in screen content (from either side).
struct Wall {
    int x = 0;
    int top = 0;
    int bottom = 0;
    bool fromLeft = false;  // a walker heading right can grab it
    bool fromRight = false; // a walker heading left can grab it
    uint64_t owner = 0;     // the window whose side it is; 0 for screen content
    int platIdx = -1;       // that window's top edge
};

struct WalkersState {
    int frameW = 0;
    int frameH = 0;
    std::vector<DesktopPlatform> platforms;
    int platformsVersion = -1; // ScreenData::desktopPlatformsVersion the platforms came from
    int floorIdx = -1;         // lowest platform (taskbar or screen bottom); walkers never jump off it
    std::vector<Wall> walls;
    std::vector<Walker> walkers;
    std::vector<ZzzParticle> particles;
    OverlayDamage damage;
    uint64_t lastTick = 0;
};

// Draws a 1-bit bitmap (bit cols-1 is the left column, or the right one when mirrored) as
// scale x scale blocks with a 1-pixel outline, top-left at (x0, y0): all outlines first, then
// the fill on top.
void DrawOutlinedBits(const Frame& f, int x0, int y0, const uint16_t* rows, int cols, int nRows,
                      int scale, uint32_t fg, uint32_t outline, bool mirror = false) {
    const unsigned leftBit = 1u << (cols - 1);
    for (int pass = 0; pass < 2; ++pass) {
        const int grow = pass == 0 ? 1 : 0;
        const uint32_t col = pass == 0 ? outline : fg;
        for (int gy = 0; gy < nRows; ++gy) {
            for (int gx = 0; gx < cols; ++gx) {
                if ((rows[gy] & (mirror ? 1u << gx : leftBit >> gx)) == 0) continue;
                const int px = x0 + gx * scale;
                const int py = y0 + gy * scale;
                FillRectPremul(f, px - grow, py - grow, px + scale + grow, py + scale + grow, col);
            }
        }
    }
}

// The 5x7 marks drawn above walkers: '!' and '^' while waving, '?' while peeking over an
// edge, 'z' and 'Z' while asleep.
void DrawGlyph(const Frame& f, int x0, int y0, char c, int scale, uint32_t fg, uint32_t outline) {
    static constexpr uint16_t kCaret[7]    = { 0x04, 0x0A, 0x11, 0x00, 0x00, 0x00, 0x00 };
    static constexpr uint16_t kLowerZ[7]   = { 0x00, 0x00, 0x1F, 0x02, 0x04, 0x08, 0x1F };
    static constexpr uint16_t kUpperZ[7]   = { 0x1F, 0x01, 0x02, 0x04, 0x08, 0x10, 0x1F };
    static constexpr uint16_t kBang[7]     = { 0x04, 0x04, 0x04, 0x04, 0x00, 0x00, 0x04 };
    static constexpr uint16_t kQuestion[7] = { 0x0E, 0x11, 0x01, 0x02, 0x04, 0x00, 0x04 };
    const uint16_t* rows = kBang;
    switch (c) {
    case '^': rows = kCaret; break;
    case 'z': rows = kLowerZ; break;
    case 'Z': rows = kUpperZ; break;
    case '?': rows = kQuestion; break;
    default: break;
    }
    DrawOutlinedBits(f, x0, y0, rows, 5, 7, scale, fg, outline);
}

void DrawBitmap11x15(const Frame& f, int cx, int bottomY, const uint16_t rows[15],
                     int scale, uint32_t fg, uint32_t outline, bool mirror = false) {
    DrawOutlinedBits(f, cx - (11 * scale) / 2, bottomY - 15 * scale, rows, 11, 15, scale, fg, outline, mirror);
}

void DrawWalkerSprite(const Frame& f, const Walker& wk, int scale, uint32_t fg, uint32_t outline) {
    static constexpr uint16_t kWalkWide[15] = {
        0x070, 0x088, 0x088, 0x070, 0x020, 0x0F8, 0x124, 0x222,
        0x020, 0x050, 0x088, 0x104, 0x104, 0x104, 0x000
    };
    static constexpr uint16_t kWalkLiftR[15] = {
        0x070, 0x088, 0x088, 0x070, 0x020, 0x0F8, 0x0A4, 0x0A2,
        0x020, 0x050, 0x048, 0x044, 0x04C, 0x040, 0x000
    };
    static constexpr uint16_t kWalkPass[15] = {
        0x070, 0x088, 0x088, 0x070, 0x020, 0x0F8, 0x0A8, 0x0A8,
        0x020, 0x020, 0x020, 0x020, 0x020, 0x070, 0x000
    };
    static constexpr uint16_t kWalkLiftL[15] = {
        0x070, 0x088, 0x088, 0x070, 0x020, 0x0F8, 0x128, 0x228,
        0x020, 0x050, 0x090, 0x110, 0x190, 0x010, 0x000
    };
    static constexpr uint16_t kFall[15] = {
        0x070, 0x088, 0x28A, 0x272, 0x124, 0x0F8, 0x020, 0x020,
        0x020, 0x050, 0x088, 0x104, 0x088, 0x000, 0x000
    };
    static constexpr uint16_t kWaveA[15] = {
        0x070, 0x088, 0x28A, 0x272, 0x124, 0x0F8, 0x020, 0x020,
        0x020, 0x050, 0x088, 0x104, 0x104, 0x104, 0x000
    };
    static constexpr uint16_t kWaveB[15] = {
        0x070, 0x088, 0x288, 0x270, 0x120, 0x0F8, 0x024, 0x022,
        0x020, 0x050, 0x088, 0x104, 0x104, 0x104, 0x000
    };
    static constexpr uint16_t kSit[15] = {
        0x000, 0x000, 0x070, 0x088, 0x088, 0x070, 0x020, 0x0F8,
        0x124, 0x124, 0x050, 0x088, 0x088, 0x088, 0x18C
    };
    static constexpr uint16_t kSleep[15] = {
        0x000, 0x000, 0x000, 0x000, 0x000, 0x000, 0x0F0, 0x108,
        0x168, 0x108, 0x0F0, 0x1F8, 0x204, 0x204, 0x3FE
    };
    // Facing right: peek leans over an edge, climb hugs a wall on the right.
    static constexpr uint16_t kPeek[15] = {
        0x000, 0x01C, 0x022, 0x022, 0x01C, 0x020, 0x1F0, 0x240,
        0x040, 0x060, 0x090, 0x108, 0x108, 0x108, 0x000
    };
    static constexpr uint16_t kClimbA[15] = {
        0x000, 0x071, 0x08A, 0x08C, 0x070, 0x020, 0x03C, 0x022,
        0x021, 0x050, 0x048, 0x086, 0x081, 0x080, 0x000
    };
    static constexpr uint16_t kClimbB[15] = {
        0x000, 0x070, 0x088, 0x089, 0x072, 0x024, 0x03C, 0x020,
        0x020, 0x050, 0x088, 0x084, 0x083, 0x080, 0x000
    };

    const int cx = static_cast<int>(std::lround(wk.x));
    const int by = static_cast<int>(std::lround(wk.y));

    if (wk.action == WalkerAction::Sleep) {
        DrawBitmap11x15(f, cx, by, kSleep, scale, fg, outline);
    } else if (wk.action == WalkerAction::Sit) {
        DrawBitmap11x15(f, cx, by + 4 * scale, kSit, scale, fg, outline);
    } else if (wk.action == WalkerAction::Wave) {
        const bool up = (static_cast<int>(wk.animPhase * 2.0f) & 1) == 0;
        DrawBitmap11x15(f, cx, by, up ? kWaveA : kWaveB, scale, fg, outline);
        DrawGlyph(f, cx - 2 * scale, by - 23 * scale, up ? '!' : '^', scale, fg, outline);
    } else if (wk.action == WalkerAction::Peek) {
        DrawBitmap11x15(f, cx, by, kPeek, scale, fg, outline, wk.dir < 0);
        DrawGlyph(f, cx - 2 * scale + wk.dir * 2 * scale, by - 23 * scale, '?', scale, fg, outline);
    } else if (wk.action == WalkerAction::Climb) {
        const bool a = (static_cast<int>(wk.animPhase * 1.4f) & 1) == 0;
        DrawBitmap11x15(f, cx, by, a ? kClimbA : kClimbB, scale, fg, outline, wk.dir < 0);
    } else if (wk.action == WalkerAction::Fall) {
        DrawBitmap11x15(f, cx, by, kFall, scale, fg, outline);
    } else {
        static constexpr const uint16_t* kCycle[4] = { kWalkWide, kWalkLiftR, kWalkPass, kWalkLiftL };
        const int step = static_cast<int>(wk.animPhase * 1.4f) & 3;
        DrawBitmap11x15(f, cx, by, kCycle[step], scale, fg, outline);
    }
}

// Everything DrawWalkerSprite can touch: the 11x15 sprite (sitting sits 4 blocks lower), the
// mark above the head and the 1-pixel outline.
IRect WalkerBox(const Walker& wk, int scale) {
    const int cx = static_cast<int>(std::lround(wk.x));
    const int by = static_cast<int>(std::lround(wk.y));
    return { cx - 6 * scale - 1, by - 24 * scale - 1, cx + 6 * scale + 1, by + 4 * scale + 2 };
}

// A walker's color for the Colors setting: its pastel, a hue that drifts with time (each
// walker a sixth of the wheel apart), or the chosen theme color for all.
void WalkerColor(uint8_t idx, float timeSec, uint8_t& r, uint8_t& g, uint8_t& b) {
    const int mode = std::clamp(g_WalkersColors, 0, WALKERS_COLORS_COUNT - 1);
    if (mode == WALKERS_COLORS_RAINBOW) {
        const float h = std::fmod(timeSec * 0.08f + static_cast<float>(idx % 6) / 6.0f, 1.0f) * 6.0f;
        const int sector = static_cast<int>(h) % 6;
        const float frac = h - std::floor(h);
        constexpr float SAT = 0.55f;
        const float lo = 255.0f * (1.0f - SAT);
        const float down = 255.0f * (1.0f - SAT * frac);
        const float up = 255.0f * (1.0f - SAT * (1.0f - frac));
        const float rgb[6][3] = {
            { 255, up, lo }, { down, 255, lo }, { lo, 255, up },
            { lo, down, 255 }, { up, lo, 255 }, { 255, lo, down },
        };
        r = static_cast<uint8_t>(rgb[sector][0]);
        g = static_cast<uint8_t>(rgb[sector][1]);
        b = static_cast<uint8_t>(rgb[sector][2]);
        return;
    }
    if (mode >= WALKERS_COLORS_FIRST_THEME) {
        const uint32_t rgb = GetColorThemeBase(mode - WALKERS_COLORS_FIRST_THEME + COLOR_THEME_GREEN, 0xFFFFFF);
        r = static_cast<uint8_t>(rgb >> 16);
        g = static_cast<uint8_t>(rgb >> 8);
        b = static_cast<uint8_t>(rgb);
        return;
    }
    static constexpr uint8_t kPal[][3] = {
        { 115, 245, 235 }, // mint cyan
        { 255, 210, 110 }, // warm gold
        { 255, 135, 165 }, // coral pink
        { 170, 255, 125 }, // lime
        { 195, 165, 255 }, // lavender
        { 255, 245, 220 }, // cream white
    };
    const uint8_t* c = kPal[idx % 6];
    r = c[0];
    g = c[1];
    b = c[2];
}

int LowestPlatform(const std::vector<DesktopPlatform>& platforms) {
    int lowest = -1;
    for (int p = 0; p < static_cast<int>(platforms.size()); ++p) {
        if (lowest < 0 || platforms[p].rect.top >= platforms[lowest].rect.top) lowest = p;
    }
    return lowest;
}

// Mock windows and one mock panel edge for headless tests, preview and hosts without desktop
// surfaces.
std::vector<DesktopPlatform> MockPlatforms(int w, int h) {
    const IRect wins[3] = {
        { w / 10, h / 5, w * 4 / 9, h * 3 / 4 },
        { w / 2, h / 3, w * 9 / 10, h * 4 / 5 },
        { w / 4, h * 3 / 5, w * 3 / 5, h - 48 },
    };
    std::vector<DesktopPlatform> out;
    for (int i = 0; i < 3; ++i) {
        DesktopPlatform p;
        p.rect = wins[i];
        p.owner = static_cast<uint64_t>(i + 1);
        p.ownerLeft = wins[i].left;
        p.climbLeft = true;
        p.climbRight = true;
        out.push_back(p);
    }
    DesktopPlatform floor;
    floor.rect = { 0, h - (std::max)(24, h / 22), w, h };
    out.push_back(floor);
    return out;
}

std::vector<IRect> MockWalls(int w, int h) {
    const int x = w * 19 / 20;
    return { { x, h / 2, x + 1, h - (std::max)(24, h / 22) } };
}

std::vector<Wall> BuildWalls(const std::vector<DesktopPlatform>& platforms, const std::vector<IRect>& content) {
    std::vector<Wall> walls;
    for (int p = 0; p < static_cast<int>(platforms.size()); ++p) {
        const DesktopPlatform& plat = platforms[p];
        if (plat.climbLeft) walls.push_back({ plat.rect.left, plat.rect.top, plat.rect.bottom, true, false, plat.owner, p });
        if (plat.climbRight) walls.push_back({ plat.rect.right, plat.rect.top, plat.rect.bottom, false, true, plat.owner, p });
    }
    for (const IRect& c : content) walls.push_back({ c.left, c.top, c.bottom, true, true, 0, -1 });
    return walls;
}

// Climbing walkers hug the wall on the side they came from: dir 1 climbs with the wall on
// their right.
float ClimbX(const Wall& wall, int dir, int scale) {
    return static_cast<float>(wall.x - dir * 6 * scale);
}

// Moves the walkers onto a new set of surfaces: a walker on a window that moved goes with it,
// one on a ledge stays if the ledge is still there or scrolled a little, one on the floor
// follows the floor, a climber stays on its wall if the wall is still there, and the rest fall.
void AdoptPlatforms(WalkersState& s, std::vector<DesktopPlatform> next, const std::vector<IRect>& contentWalls,
                    int frameH, int scale) {
    const int nextFloor = LowestPlatform(next);
    std::vector<Wall> nextWalls = BuildWalls(next, contentWalls);
    for (Walker& wk : s.walkers) {
        int found = -1;
        float nx = wk.x;
        float ny = wk.y;
        if (wk.action == WalkerAction::Climb) {
            if (wk.wallIdx < 0 || wk.wallIdx >= static_cast<int>(s.walls.size())) continue;
            const Wall& old = s.walls[wk.wallIdx];
            for (int w = 0; w < static_cast<int>(nextWalls.size()) && found < 0; ++w) {
                const Wall& cand = nextWalls[w];
                if (cand.fromLeft != old.fromLeft || cand.fromRight != old.fromRight) continue;
                const bool same = old.owner != 0
                    ? cand.owner == old.owner
                    : std::abs(cand.x - old.x) <= 4 && cand.top < old.bottom && cand.bottom > old.top;
                if (!same) continue;
                found = w;
                nx = ClimbX(cand, wk.dir, scale);
                ny = std::clamp(wk.y + static_cast<float>(cand.top - old.top), static_cast<float>(cand.top),
                                static_cast<float>(cand.bottom));
            }
            if (found >= 0) {
                wk.wallIdx = found;
                wk.x = nx;
                wk.y = ny;
                continue;
            }
        } else if (wk.platIdx >= 0 && wk.platIdx < static_cast<int>(s.platforms.size())) {
            const DesktopPlatform& old = s.platforms[wk.platIdx];
            if (wk.platIdx == s.floorIdx) {
                found = nextFloor;
                if (found >= 0) ny = static_cast<float>(next[found].rect.top);
            } else if (old.owner != 0) {
                for (int p = 0; p < static_cast<int>(next.size()) && found < 0; ++p) {
                    const DesktopPlatform& cand = next[p];
                    if (cand.owner != old.owner) continue;
                    const float x = wk.x + static_cast<float>(cand.ownerLeft - old.ownerLeft);
                    if (x < cand.rect.left || x > cand.rect.right) continue;
                    found = p;
                    nx = x;
                    ny = static_cast<float>(cand.rect.top);
                }
            } else if (old.ledge) {
                float bestDy = static_cast<float>(frameH) / 3.0f;
                for (int p = 0; p < static_cast<int>(next.size()); ++p) {
                    const DesktopPlatform& cand = next[p];
                    if (!cand.ledge || std::abs(cand.rect.left - old.rect.left) > 12 ||
                        std::abs(cand.rect.right - old.rect.right) > 12) continue;
                    const float dy = std::abs(static_cast<float>(cand.rect.top - old.rect.top));
                    if (dy < bestDy) {
                        bestDy = dy;
                        found = p;
                        ny = static_cast<float>(cand.rect.top);
                    }
                }
            }
            if (found >= 0) {
                wk.platIdx = found;
                wk.x = nx;
                wk.y = ny;
                continue;
            }
        } else {
            continue; // falling
        }
        wk.action = WalkerAction::Fall;
        wk.platIdx = -1;
        wk.wallIdx = -1;
        wk.vx = 0.0f;
        wk.vy = 0.0f;
    }
    s.platforms = std::move(next);
    s.walls = std::move(nextWalls);
    s.floorIdx = nextFloor;
}

void SpawnWalker(Walker& wk, const WalkersState& s, int w) {
    const int nPlat = static_cast<int>(s.platforms.size());
    const int pPick = Rand() % nPlat;
    const IRect& plat = s.platforms[pPick].rect;
    const int span = (std::max)(1, plat.right - plat.left - 24);
    const int rx = plat.left + 12 + (Rand() % span);
    const int dir = (Rand() % 2) == 0 ? 1 : -1;
    const uint8_t col = static_cast<uint8_t>(Rand() % 6);
    const float timer = 2.5f + static_cast<float>(Rand() % 45) * 0.1f;

    wk.x = static_cast<float>(std::clamp(rx, 16, (std::max)(16, w - 16)));
    wk.y = static_cast<float>(plat.top);
    wk.dir = dir;
    wk.vx = dir * 55.0f;
    wk.vy = 0.0f;
    wk.platIdx = pPick;
    wk.action = WalkerAction::Walk;
    wk.stateTimer = timer;
    wk.waveCooldown = 1.5f;
    wk.animPhase = static_cast<float>(Rand() % 100) * 0.05f;
    wk.colorIdx = col;
}

} // namespace

void RenderWindowWalkers(const Frame& frame, ScreenData* data) {
    if (frame.width <= 0 || frame.height <= 0 || !data) return;

    auto& s = data->GetCustomState<WalkersState>(WALKERS_ID);
    const uint64_t now = NowMs();
    const int baseScale = std::clamp(g_WalkersScale, 1, 4);
    const int scale = (std::max)(1, (baseScale * (std::max)(360, frame.height)) / 720);
    if (s.frameW != frame.width || s.frameH != frame.height || s.platforms.empty()) {
        s.frameW = frame.width;
        s.frameH = frame.height;
        const bool mock = data->desktopPlatforms.empty();
        s.platforms = mock ? MockPlatforms(frame.width, frame.height) : data->desktopPlatforms;
        s.walls = BuildWalls(s.platforms, mock ? MockWalls(frame.width, frame.height) : data->desktopWalls);
        s.platformsVersion = data->desktopPlatformsVersion;
        s.floorIdx = LowestPlatform(s.platforms);
        s.walkers.clear();
        s.particles.clear();
        s.lastTick = now;
    } else if (s.platformsVersion != data->desktopPlatformsVersion && !data->desktopPlatforms.empty()) {
        // Windows moved or screen content changed: the host found the surfaces again.
        AdoptPlatforms(s, data->desktopPlatforms, data->desktopWalls, frame.height, scale);
        s.platformsVersion = data->desktopPlatformsVersion;
    }

    const float dt = static_cast<float>((std::min<uint64_t>)(now - s.lastTick, 150)) / 1000.0f;
    s.lastTick = now;
    const float timeSec = static_cast<float>(now - data->startTime) / 1000.0f;

    const int targetCount = std::clamp(g_WalkersCount, 2, 20);
    const float speed = static_cast<float>(std::clamp(g_WalkersSpeed, 0.5, 2.5));

    while (static_cast<int>(s.walkers.size()) < targetCount) {
        Walker wk;
        SpawnWalker(wk, s, frame.width);
        s.walkers.push_back(wk);
    }
    if (static_cast<int>(s.walkers.size()) > targetCount) {
        s.walkers.resize(targetCount);
    }

    const float walkSpeed = 88.0f * speed * (static_cast<float>(scale) * 0.65f);
    const float climbSpeed = walkSpeed * 0.45f;
    const float gravity = 520.0f * (static_cast<float>(scale) * 0.65f);
    const float jumpVel = -220.0f * (static_cast<float>(scale) * 0.65f);

    auto tryJumpUp = [&](Walker& wk) -> bool {
        if (s.platforms.size() < 2) return false;
        int bestIdx = -1;
        float bestDist = 1e9f;
        for (int p = 0; p < static_cast<int>(s.platforms.size()); ++p) {
            const IRect& cand = s.platforms[p].rect;
            if (cand.top >= wk.y - 24.0f || cand.top < 28) continue;
            const float dy = wk.y - static_cast<float>(cand.top);
            if (dy > frame.height * 0.55f) continue;
            const float cx = std::clamp(wk.x, static_cast<float>(cand.left + 16), static_cast<float>(cand.right - 16));
            const float dx = std::abs(cx - wk.x);
            if (dx > frame.width * 0.35f) continue;
            const float score = dy + dx * 0.6f;
            if (score < bestDist) {
                bestDist = score;
                bestIdx = p;
            }
        }
        if (bestIdx < 0) return false;
        const IRect& target = s.platforms[bestIdx].rect;
        const float tx = std::clamp(wk.x, static_cast<float>(target.left + 16), static_cast<float>(target.right - 16));
        const float dy = wk.y - static_cast<float>(target.top);
        const float needVy = -std::sqrt(2.0f * gravity * (dy + 22.0f * scale));
        const float flightTime = std::abs(needVy) / gravity;
        wk.action = WalkerAction::Fall;
        wk.platIdx = -1;
        wk.vy = needVy;
        wk.vx = (tx - wk.x) / (std::max)(0.25f, flightTime);
        if (std::abs(wk.vx) > 4.0f) wk.dir = wk.vx >= 0.0f ? 1 : -1;
        return true;
    };

    // A wall the walker's hands reach as it walks past: its top is above the walker, its
    // bottom no lower than where the walker's raised hands are.
    auto tryClimb = [&](Walker& wk, float prevX) -> bool {
        const float reach = 9.0f * scale;
        for (int w = 0; w < static_cast<int>(s.walls.size()); ++w) {
            const Wall& wall = s.walls[w];
            if (!(wk.dir > 0 ? wall.fromLeft : wall.fromRight)) continue;
            const float wallX = static_cast<float>(wall.x);
            const float front = wk.x + wk.dir * reach;
            const float prevFront = prevX + wk.dir * reach;
            if ((prevFront - wallX) * (front - wallX) > 0.0f) continue;
            if (wall.top > wk.y - 24.0f * scale || wall.bottom < wk.y - 13.0f * scale) continue;
            if (wk.y - wall.top > frame.height * 0.7f) continue;
            if (Rand() % 100 >= 40) return false;
            wk.action = WalkerAction::Climb;
            wk.platIdx = -1;
            wk.wallIdx = w;
            wk.x = ClimbX(wall, wk.dir, scale);
            return true;
        }
        return false;
    };

    auto startFall = [&](Walker& wk, float vxScale, float vyScale) {
        wk.action = WalkerAction::Fall;
        wk.platIdx = -1;
        wk.vx = wk.dir * walkSpeed * vxScale;
        wk.vy = jumpVel * vyScale;
    };

    auto resumeWalk = [](Walker& wk) {
        wk.action = WalkerAction::Walk;
        wk.stateTimer = 1.2f + static_cast<float>(Rand() % 18) * 0.1f;
    };

    // Over the top of a wall: onto the window's edge, onto a ledge meeting the wall's top, or
    // a hop over it.
    auto finishClimb = [&](Walker& wk, const Wall& wall) {
        wk.wallIdx = -1;
        wk.y = static_cast<float>(wall.top);
        const float landX = static_cast<float>(wall.x) + wk.dir * 10.0f * scale;
        int target = wall.platIdx;
        for (int p = 0; p < static_cast<int>(s.platforms.size()) && target < 0; ++p) {
            const IRect& r = s.platforms[p].rect;
            if (std::abs(r.top - wall.top) <= 6 * scale && landX >= r.left && landX <= r.right) target = p;
        }
        if (target < 0) {
            startFall(wk, 0.6f, 0.6f);
            return;
        }
        const IRect& r = s.platforms[target].rect;
        wk.platIdx = target;
        wk.y = static_cast<float>(r.top);
        wk.x = std::clamp(landX, static_cast<float>(r.left), static_cast<float>(r.right));
        resumeWalk(wk);
    };

    // Update each walker's state machine
    for (size_t i = 0; i < s.walkers.size(); ++i) {
        Walker& wk = s.walkers[i];
        wk.animPhase += dt * 6.0f * speed;
        if (wk.waveCooldown > 0.0f) wk.waveCooldown -= dt;

        if (wk.action == WalkerAction::Walk) {
            if (wk.platIdx < 0 || wk.platIdx >= static_cast<int>(s.platforms.size())) {
                wk.action = WalkerAction::Fall;
                continue;
            }
            const IRect& plat = s.platforms[wk.platIdx].rect;
            const float prevX = wk.x;
            wk.x += wk.dir * walkSpeed * dt;
            wk.y = static_cast<float>(plat.top);
            wk.stateTimer -= dt;

            // Check nearby walkers on the same platform to wave at each other
            if (wk.waveCooldown <= 0.0f) {
                for (size_t j = i + 1; j < s.walkers.size(); ++j) {
                    Walker& other = s.walkers[j];
                    if (other.action == WalkerAction::Walk && other.platIdx == wk.platIdx &&
                        other.waveCooldown <= 0.0f && std::abs(other.x - wk.x) < 54.0f * scale) {
                        for (Walker* w : { &wk, &other }) {
                            w->action = WalkerAction::Wave;
                            w->stateTimer = 1.1f;
                            w->waveCooldown = 4.0f;
                        }
                        break;
                    }
                }
                if (wk.action == WalkerAction::Wave) continue;
            }

            if (tryClimb(wk, prevX)) continue;

            // Reached platform edge: peek over it, sit dangling legs, or turn around
            const float margin = 8.0f * scale;
            if (wk.x <= plat.left + margin || wk.x >= plat.right - margin) {
                const bool isFloor = wk.platIdx == s.floorIdx;
                const int edgeRoll = Rand() % 100;
                wk.x = std::clamp(wk.x, plat.left + margin, plat.right - margin);
                if (!isFloor && edgeRoll < 55) {
                    wk.action = WalkerAction::Peek;
                    wk.stateTimer = 0.9f + static_cast<float>(Rand() % 6) * 0.1f;
                } else if (!isFloor && edgeRoll < 75) {
                    wk.action = WalkerAction::Sit;
                    wk.stateTimer = 1.6f + static_cast<float>(Rand() % 20) * 0.1f;
                } else {
                    wk.dir = -wk.dir;
                }
            } else if (wk.stateTimer <= 0.0f) {
                const int roll = Rand() % 100;
                if (roll < 32 && tryJumpUp(wk)) {
                    continue;
                } else if (roll < 55) {
                    startFall(wk, 0.9f, 0.85f); // playful hop in stride
                } else if (roll < 74) {
                    wk.action = WalkerAction::Sleep;
                    wk.stateTimer = 2.0f + static_cast<float>(Rand() % 22) * 0.1f;
                    wk.puffTimer = 0.4f;
                } else if (roll < 86 && wk.platIdx != s.floorIdx) {
                    startFall(wk, 0.85f, 0.95f);
                } else {
                    if ((Rand() % 3) == 0) wk.dir = -wk.dir;
                    wk.stateTimer = 1.1f + static_cast<float>(Rand() % 18) * 0.1f;
                }
            }
        } else if (wk.action == WalkerAction::Peek) {
            wk.stateTimer -= dt;
            if (wk.stateTimer <= 0.0f) {
                if (Rand() % 100 < 65) {
                    startFall(wk, 1.1f, 0.75f);
                } else {
                    wk.dir = -wk.dir; // changed its mind
                    resumeWalk(wk);
                }
            }
        } else if (wk.action == WalkerAction::Climb) {
            if (wk.wallIdx < 0 || wk.wallIdx >= static_cast<int>(s.walls.size())) {
                wk.wallIdx = -1;
                wk.action = WalkerAction::Fall;
                continue;
            }
            wk.y -= climbSpeed * dt;
            if (wk.y <= static_cast<float>(s.walls[wk.wallIdx].top)) finishClimb(wk, s.walls[wk.wallIdx]);
        } else if (wk.action == WalkerAction::Sit) {
            wk.stateTimer -= dt;
            if (wk.stateTimer <= 0.0f) {
                if ((Rand() % 2) == 0 && wk.platIdx != s.floorIdx) {
                    startFall(wk, 0.9f, 0.7f);
                } else {
                    wk.dir = -wk.dir;
                    resumeWalk(wk);
                }
            }
        } else if (wk.action == WalkerAction::Sleep) {
            wk.stateTimer -= dt;
            wk.puffTimer -= dt;
            if (g_WalkersShowParticles && wk.puffTimer <= 0.0f && s.particles.size() < 40) {
                wk.puffTimer = 0.35f + static_cast<float>(Rand() % 40) * 0.01f;
                ZzzParticle zp;
                zp.x = wk.x + 8.0f * scale;
                zp.y = wk.y - 16.0f * scale;
                zp.vy = -22.0f * scale;
                zp.ch = (Rand() % 2) == 0 ? 'z' : 'Z';
                zp.colorIdx = wk.colorIdx;
                s.particles.push_back(zp);
            }
            if (wk.stateTimer <= 0.0f) resumeWalk(wk);
        } else if (wk.action == WalkerAction::Wave) {
            wk.stateTimer -= dt;
            if (wk.stateTimer <= 0.0f) resumeWalk(wk);
        } else { // Fall
            const float prevY = wk.y;
            wk.x += wk.vx * dt;
            wk.vy += gravity * dt;
            wk.y += wk.vy * dt;

            if (wk.x < 12.0f) {
                wk.x = 12.0f;
                wk.vx = std::abs(wk.vx);
                wk.dir = 1;
            } else if (wk.x > frame.width - 12.0f) {
                wk.x = frame.width - 12.0f;
                wk.vx = -std::abs(wk.vx);
                wk.dir = -1;
            }

            if (wk.vy > 0.0f) {
                for (int p = 0; p < static_cast<int>(s.platforms.size()); ++p) {
                    const IRect& plat = s.platforms[p].rect;
                    if (wk.x >= plat.left && wk.x <= plat.right &&
                        prevY <= plat.top + 3.0f && wk.y >= plat.top) {
                        wk.y = static_cast<float>(plat.top);
                        wk.vy = 0.0f;
                        wk.platIdx = p;
                        wk.action = WalkerAction::Walk;
                        wk.stateTimer = 1.0f + static_cast<float>(Rand() % 18) * 0.1f;
                        break;
                    }
                }
            }
            if (wk.y > frame.height + 40.0f) {
                SpawnWalker(wk, s, frame.width);
                wk.y = -10.0f;
                wk.action = WalkerAction::Fall;
                wk.platIdx = -1;
            }
        }
    }

    // Update floating 'z'/'Z' particles
    for (size_t i = 0; i < s.particles.size();) {
        ZzzParticle& p = s.particles[i];
        p.age += dt;
        if (p.age >= p.life || !g_WalkersShowParticles) {
            s.particles.erase(s.particles.begin() + static_cast<ptrdiff_t>(i));
            continue;
        }
        p.y += p.vy * dt;
        p.x += std::sin(p.age * 4.0f) * 6.0f * dt;
        ++i;
    }

    // Only the boxes walkers and particles cover now or covered last frame are redrawn.
    const bool showPlatforms = g_WalkersShowPlatforms;
    if (showPlatforms) {
        for (const DesktopPlatform& plat : s.platforms) {
            s.damage.Add({ plat.rect.left, plat.rect.top, plat.rect.right, plat.rect.top + 2 });
        }
        for (const Wall& wall : s.walls) s.damage.Add({ wall.x - 1, wall.top, wall.x + 1, wall.bottom });
    }
    for (const Walker& wk : s.walkers) s.damage.Add(WalkerBox(wk, scale));
    for (const ZzzParticle& p : s.particles) {
        const int px = static_cast<int>(p.x);
        const int py = static_cast<int>(p.y);
        s.damage.Add({ px - 1, py - 1, px + 5 * scale + 1, py + 7 * scale + 1 });
    }
    s.damage.Begin(frame, *data);

    if (showPlatforms) {
        const uint32_t floorCol = PremulARGB(210, 255, 220, 60);
        const uint32_t windowCol = PremulARGB(210, 255, 60, 210);
        const uint32_t ledgeCol = PremulARGB(210, 255, 150, 40);
        const uint32_t sideCol = PremulARGB(210, 60, 220, 255);
        const uint32_t contentWallCol = PremulARGB(210, 120, 255, 120);
        for (int p = 0; p < static_cast<int>(s.platforms.size()); ++p) {
            const DesktopPlatform& plat = s.platforms[p];
            const IRect& r = plat.rect;
            const uint32_t col = p == s.floorIdx ? floorCol : plat.ledge ? ledgeCol : windowCol;
            FillRectPremul(frame, r.left, r.top, r.right, r.top + 2, col);
        }
        for (const Wall& wall : s.walls) {
            FillRectPremul(frame, wall.x - 1, wall.top, wall.x + 1, wall.bottom, wall.owner != 0 ? sideCol : contentWallCol);
        }
    }

    // Draw walkers
    const uint32_t outline = PremulARGB(215, 10, 12, 18);
    for (const Walker& wk : s.walkers) {
        uint8_t r = 0, g = 0, b = 0;
        WalkerColor(wk.colorIdx, timeSec, r, g, b);
        DrawWalkerSprite(frame, wk, scale, PremulARGB(248, r, g, b), outline);
    }

    // Draw floating 'z'/'Z' particles
    for (const ZzzParticle& p : s.particles) {
        const float env = 1.0f - (p.age / p.life);
        const uint8_t a = static_cast<uint8_t>(std::clamp(env * 235.0f, 0.0f, 255.0f));
        if (a == 0) continue;
        uint8_t r = 0, g = 0, b = 0;
        WalkerColor(p.colorIdx, timeSec, r, g, b);
        DrawGlyph(frame, static_cast<int>(p.x), static_cast<int>(p.y), p.ch, scale,
                  PremulARGB(a, r, g, b), PremulARGB(static_cast<uint8_t>(a * 3 / 4), 10, 12, 18));
    }
}

REGISTER_SCREENSAVER(
    WALKERS_ID,
    L"Window Walkers",
    "walkers",
    { "walkers", "walk", "pet", "shimeji" },
    WRAP_FRAME(RenderWindowWalkers),
    GetWalkersSettings(),
    true,
    true
);
