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
    Climb,  // hangs on a wall (wallIdx) and climbs to its top
    Mantle, // pulls itself up over the top of the wall and steps on
    DoorIn, // pulls its door open (stateTimer > 0 while pulling), then walks in
    Inside, // gone through a door; comes out of another one when stateTimer runs out
    DoorOut,// hidden behind its exit door until the door has swung open
    Slide,  // at a window's edge, swings over it and slides down the side (wallIdx)
    Lift,   // reaches for a piece of the screen (chunkId), then raises it over its head
    Carry,  // walks around with the piece over its head, then puts it down
};

struct Walker {
    float x = 0.0f;
    float y = 0.0f;
    float vx = 0.0f;
    float vy = 0.0f;
    int dir = 1;
    int platIdx = -1; // platform stood on, -1 while falling or climbing
    int wallIdx = -1; // wall climbed, or jumped at to grab
    WalkerAction action = WalkerAction::Fall;
    float stateTimer = 0.0f;
    float waveCooldown = 0.0f;
    float animPhase = 0.0f;
    int doorId = -1;     // the door it is opening or coming out of
    float travel = 0.0f; // pixels climbed, to step the climb poses with the motion
    int chunkId = -1;    // the piece of screen it lifts or carries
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

// A door cut out of the desktop itself: the walker grabs a piece of the real screen and swings
// it open toward the viewer, showing an LCD-subpixel tunnel behind; swung shut it fits back with no
// trace. Without a copy of the desktop (no host support, preview, tests) it is a wooden door.
constexpr float DOOR_OPEN_S = 0.6f;
constexpr float DOOR_CLOSE_S = 0.5f;
constexpr float DOOR_WAIT_S = 0.6f; // longest wait for the desktop copy

struct Door {
    int id = 0;
    IRect rect;                 // the piece of screen, in frame pixels
    bool hingeRight = false;
    bool ready = false;         // its desktop copy arrived, or will not come
    float waited = 0.0f;
    float age = 0.0f;           // since it started to swing open
    float hold = 0.0f;          // seconds it stays open
    std::vector<uint32_t> leaf; // the desktop pixels it is cut from (0x00RRGGBB rows)

    float Life() const { return DOOR_OPEN_S + hold + DOOR_CLOSE_S; }
    float Openness() const {
        if (!ready) return 0.0f;
        if (age < DOOR_OPEN_S) return age / DOOR_OPEN_S;
        if (age < DOOR_OPEN_S + hold) return 1.0f;
        return (std::max)(0.0f, 1.0f - (age - DOOR_OPEN_S - hold) / DOOR_CLOSE_S);
    }
};

// A piece of the screen a walker picks up and carries off: where it was taken from shows the
// bare LCD subpixels for a while, fading as the screen fills back in, and wherever it is put
// down it fades away too.
constexpr float CHUNK_LIFT_S = 0.35f;
constexpr float CHUNK_HOLE_S = 5.0f;
constexpr float CHUNK_FADE_S = 2.5f;

struct Chunk {
    int id = 0;
    IRect src;                // where it was cut from
    IRect at;                 // where it is drawn now
    bool ready = false;       // its desktop copy arrived, or will not come
    float waited = 0.0f;
    float holeAge = 0.0f;     // since it was lifted off the screen
    float looseAge = -1.0f;   // since it was put down; < 0 while a walker holds it
    std::vector<uint32_t> px; // the desktop pixels (0x00RRGGBB rows); empty: nothing came

    bool Lifted() const { return ready && !px.empty(); }
    bool Done() const { return looseAge >= CHUNK_FADE_S && holeAge >= CHUNK_HOLE_S; }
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
    std::vector<Door> doors;
    int nextDoorId = 0;
    std::vector<Chunk> chunks;
    int nextChunkId = 0;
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
    // Hands up holding something over its head, legs apart then passing.
    static constexpr uint16_t kCarryA[15] = {
        0x174, 0x18C, 0x18C, 0x174, 0x124, 0x1FC, 0x020, 0x020,
        0x020, 0x050, 0x088, 0x104, 0x104, 0x104, 0x000
    };
    static constexpr uint16_t kCarryB[15] = {
        0x174, 0x18C, 0x18C, 0x174, 0x124, 0x1FC, 0x020, 0x020,
        0x020, 0x020, 0x020, 0x020, 0x020, 0x070, 0x000
    };
    // Side view facing right, mirrored when heading left: stepping over the top of a wall.
    static constexpr uint16_t kPassing[15] = {
        0x070, 0x088, 0x08C, 0x070, 0x020, 0x020, 0x070, 0x0A8,
        0x020, 0x020, 0x030, 0x028, 0x028, 0x020, 0x000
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
    static constexpr uint16_t kReach[15] = {
        0x070, 0x088, 0x08C, 0x070, 0x020, 0x03F, 0x060, 0x0A0,
        0x020, 0x050, 0x088, 0x088, 0x088, 0x18C, 0x000
    };
    static constexpr uint16_t kClimbA[15] = {
        0x000, 0x071, 0x08A, 0x08C, 0x070, 0x020, 0x03C, 0x022,
        0x021, 0x050, 0x048, 0x086, 0x081, 0x080, 0x000
    };
    static constexpr uint16_t kClimbB[15] = {
        0x000, 0x070, 0x088, 0x089, 0x072, 0x024, 0x03C, 0x020,
        0x020, 0x050, 0x088, 0x084, 0x083, 0x080, 0x000
    };

    if (wk.action == WalkerAction::Inside || wk.action == WalkerAction::DoorOut) return;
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
    } else if (wk.action == WalkerAction::Carry || (wk.action == WalkerAction::Lift && wk.stateTimer < 0.0f)) {
        const bool a = wk.action == WalkerAction::Lift || (static_cast<int>(wk.animPhase * 1.4f) & 1) == 0;
        DrawBitmap11x15(f, cx, by, a ? kCarryA : kCarryB, scale, fg, outline);
    } else if ((wk.action == WalkerAction::DoorIn && wk.stateTimer > 0.0f) || wk.action == WalkerAction::Lift) {
        DrawBitmap11x15(f, cx, by, kReach, scale, fg, outline, wk.dir < 0);
    } else if (wk.action == WalkerAction::Mantle) {
        // Hangs on while its feet are well below the top (stateTimer), then steps over.
        const bool hauling = wk.stateTimer > 6.0f * scale;
        DrawBitmap11x15(f, cx, by, hauling ? kClimbA : kPassing, scale, fg, outline, wk.dir < 0);
    } else if (wk.action == WalkerAction::Slide) {
        DrawBitmap11x15(f, cx, by, kClimbA, scale, fg, outline, wk.dir < 0);
    } else if (wk.action == WalkerAction::Climb) {
        const bool a = (static_cast<int>(wk.travel / (4.0f * scale)) & 1) == 0;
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

// The piece of screen a door is cut from: centered on x, standing on y.
IRect DoorRect(float x, float y, int scale) {
    const int w = 10 * scale;
    const int h = 18 * scale;
    const int x0 = static_cast<int>(std::lround(x)) - w / 2;
    const int bottom = static_cast<int>(std::lround(y));
    return { x0, bottom - h, x0 + w, bottom };
}

uint32_t ShadeRgb(uint32_t c, float k) {
    const auto ch = [k](uint32_t v) { return static_cast<uint32_t>((std::min)(255.0f, static_cast<float>(v & 0xFF) * k)); };
    return 0xFF000000u | (ch(c >> 16) << 16) | (ch(c >> 8) << 8) | ch(c);
}

// The hole: a tunnel lined with magnified LCD subpixels (red, green and blue stripes in
// cells) flowing out of a vanishing point that drifts, darker the deeper it goes, each stripe
// as bright as that channel of the cut-out piece, with a dark crack along the cut. The leaf: the cut-out
// piece turning up to 80 degrees toward the viewer on its hinge, each column a slice of it in
// perspective (narrower as it turns, the free edge taller and the face darker).
void DrawDoor(const Frame& f, const Door& d, int scale, float timeSec) {
    const float open = d.Openness();
    if (open <= 0.0f) return; // shut: the desktop itself shows, nothing to draw
    const IRect& r = d.rect;
    const int w = r.right - r.left;
    const int h = r.bottom - r.top;
    const float hw = static_cast<float>(w) * 0.5f;
    const float hh = static_cast<float>(h) * 0.5f;
    const float vpX = static_cast<float>(r.left) + hw + std::sin(timeSec * 1.3f) * hw * 0.35f;
    const float vpY = static_cast<float>(r.top) + hh * 0.85f + std::cos(timeSec * 0.9f) * hh * 0.2f;
    float tint[3] = { 0.5f, 0.5f, 0.5f };
    if (!d.leaf.empty()) {
        uint64_t sum[3] = {};
        for (const uint32_t c : d.leaf) {
            sum[0] += (c >> 16) & 0xFF;
            sum[1] += (c >> 8) & 0xFF;
            sum[2] += c & 0xFF;
        }
        for (int ch = 0; ch < 3; ++ch) {
            tint[ch] = static_cast<float>(sum[ch]) / (255.0f * static_cast<float>(d.leaf.size()));
        }
    }
    const IRect hole = IntersectRects(r, f.Bounds());
    for (int y = hole.top; y < hole.bottom; ++y) {
        uint32_t* row = f.Row(y);
        const float dy = (static_cast<float>(y) + 0.5f - vpY) / hh;
        for (int x = hole.left; x < hole.right; ++x) {
            const float dx = (static_cast<float>(x) + 0.5f - vpX) / hw;
            const float ax = std::abs(dx);
            const float ay = std::abs(dy) * 0.85f;
            const bool side = ax >= ay;
            const float depth = 1.0f / (std::max)((std::max)(ax, ay), 0.06f);
            // Across the wall, then into it: sides and floor/ceiling get their own offsets.
            float across = side ? dy / (std::max)(ax, 0.06f) : dx / (std::max)(ay, 0.06f);
            if (side) across += dx < 0.0f ? 3.1f : 0.0f;
            else across += 7.3f;
            const float sub = across * 9.0f;
            const float along = (depth + timeSec * 1.5f) * 2.4f;
            const bool gap = sub - std::floor(sub) < 0.18f || along - std::floor(along) < 0.2f;
            uint32_t rgb = 0x060608;
            if (!gap) {
                const int stripe = ((static_cast<int>(std::floor(sub)) % 3) + 3) % 3;
                const auto level = static_cast<uint32_t>(255.0f * (0.35f + 0.65f * tint[stripe]));
                rgb = level << (16 - 8 * stripe);
            }
            row[x] = ShadeRgb(rgb, std::exp(-(depth - 1.0f) * 0.28f));
        }
    }
    const uint32_t crack = PremulARGB(255, 8, 8, 12);
    FillRectPremul(f, r.left, r.top, r.right, r.top + 1, crack);
    FillRectPremul(f, r.left, r.top, r.left + 1, r.bottom, crack);
    FillRectPremul(f, r.right - 1, r.top, r.right, r.bottom, crack);

    const float angle = open * 1.4f;
    const int leafW = static_cast<int>(std::lround(static_cast<float>(w) * std::cos(angle)));
    const float grow = static_cast<float>(h) * 0.2f * std::sin(angle);
    const float face = 1.0f - 0.35f * std::sin(angle);
    for (int k = 0; k < leafW; ++k) {
        const float t = leafW > 1 ? static_cast<float>(k) / static_cast<float>(leafW - 1) : 0.0f;
        const int x = d.hingeRight ? r.right - 1 - k : r.left + k;
        if (x < 0 || x >= f.width) continue;
        const int fromHinge = (std::min)(w - 1, k * w / leafW);
        const int srcCol = d.hingeRight ? w - 1 - fromHinge : fromHinge;
        const int top = r.top - static_cast<int>(grow * t * 0.5f);
        const int bottom = r.bottom + static_cast<int>(grow * t * 0.25f);
        const float shade = k == leafW - 1 ? face * 0.45f : face;
        for (int y = (std::max)(0, top); y < (std::min)(f.height, bottom); ++y) {
            const int srcRow = std::clamp((y - top) * h / (std::max)(1, bottom - top), 0, h - 1);
            uint32_t c = 0x704A2A; // wood
            if (!d.leaf.empty()) {
                c = d.leaf[static_cast<size_t>(srcRow) * w + srcCol];
            } else if ((srcCol / scale) % 4 == 0) {
                c = 0x5A3A20;
            }
            f.Row(y)[x] = ShadeRgb(c, shade);
        }
    }
}

// The piece of screen held over a walker's head: chunk-sized, its bottom at the raised hands.
IRect CarryRect(float x, float y, int scale) {
    const int cx = static_cast<int>(std::lround(x));
    const int by = static_cast<int>(std::lround(y));
    return { cx - 6 * scale, by - 23 * scale, cx + 6 * scale, by - 14 * scale };
}

// Where a walker cuts a piece out or puts it down: just ahead of it, standing on y.
IRect ChunkRect(float x, float y, int scale) {
    const int cx = static_cast<int>(std::lround(x));
    const int bottom = static_cast<int>(std::lround(y));
    return { cx - 6 * scale, bottom - 9 * scale, cx + 6 * scale, bottom };
}

// The bare screen where a piece was lifted off: dim LCD subpixel stripes in the colors it had,
// fading out as the desktop fills back in.
void DrawChunkHole(const Frame& f, const Chunk& c, int scale) {
    const float fill = c.holeAge / CHUNK_HOLE_S;
    if (fill >= 1.0f) return;
    float tint[3] = {};
    for (const uint32_t px : c.px) {
        tint[0] += static_cast<float>((px >> 16) & 0xFF);
        tint[1] += static_cast<float>((px >> 8) & 0xFF);
        tint[2] += static_cast<float>(px & 0xFF);
    }
    const float n = 255.0f * static_cast<float>(c.px.size());
    const auto alpha = static_cast<uint8_t>(255.0f * (1.0f - fill * fill));
    const int cell = (std::max)(1, scale);
    const IRect r = IntersectRects(c.src, f.Bounds());
    for (int y = r.top; y < r.bottom; ++y) {
        uint32_t* row = f.Row(y);
        const bool gap = ((y - c.src.top) / cell) % 4 == 3;
        for (int x = r.left; x < r.right; ++x) {
            const int col = (x - c.src.left) / cell;
            uint8_t ch[3] = { 4, 4, 6 };
            if (!gap && col % 4 != 3) {
                const int stripe = col % 4;
                ch[stripe] = static_cast<uint8_t>(255.0f * (0.15f + 0.45f * tint[stripe] / n));
            }
            BlendPremul(row[x], PremulARGB(alpha, ch[0], ch[1], ch[2]));
        }
    }
}

// The piece itself, wherever it is now, with a dark rim; fading once put down.
void DrawChunk(const Frame& f, const Chunk& c) {
    const float fade = c.looseAge < 0.0f ? 1.0f : 1.0f - c.looseAge / CHUNK_FADE_S;
    if (fade <= 0.0f) return;
    const auto alpha = static_cast<uint8_t>(255.0f * fade);
    const IRect& a = c.at;
    const int w = c.src.right - c.src.left;
    const int h = c.src.bottom - c.src.top;
    const IRect rim = IntersectRects({ a.left - 1, a.top - 1, a.right + 1, a.bottom + 1 }, f.Bounds());
    for (int y = rim.top; y < rim.bottom; ++y) {
        uint32_t* row = f.Row(y);
        const int sy = std::clamp((y - a.top) * h / (std::max)(1, a.bottom - a.top), 0, h - 1);
        for (int x = rim.left; x < rim.right; ++x) {
            const bool edge = y < a.top || y >= a.bottom || x < a.left || x >= a.right;
            uint32_t rgb = 0x0A0C12;
            if (!edge) {
                const int sx = std::clamp((x - a.left) * w / (std::max)(1, a.right - a.left), 0, w - 1);
                rgb = c.px[static_cast<size_t>(sy) * w + sx];
            }
            BlendPremul(row[x], PremulARGB(alpha, static_cast<uint8_t>(rgb >> 16), static_cast<uint8_t>(rgb >> 8),
                                           static_cast<uint8_t>(rgb)));
        }
    }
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
        if (wk.action == WalkerAction::Climb || wk.action == WalkerAction::Mantle || wk.action == WalkerAction::Slide) {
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
            wk.wallIdx = -1; // falling; a pending grab may point at a wall that is gone
            continue;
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
        s.doors.clear();
        s.chunks.clear();
        data->desktopCopies.clear();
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

    // A wall within reach as the walker passes it: its top well above the walker and its
    // bottom at most a small jump up. When the wall starts above its feet, the walker jumps
    // and grabs it at the top of the jump.
    auto tryClimb = [&](Walker& wk, float prevX) -> bool {
        const float reach = 9.0f * scale;
        for (int w = 0; w < static_cast<int>(s.walls.size()); ++w) {
            const Wall& wall = s.walls[w];
            if (!(wk.dir > 0 ? wall.fromLeft : wall.fromRight)) continue;
            const float wallX = static_cast<float>(wall.x);
            const float front = wk.x + wk.dir * reach;
            const float prevFront = prevX + wk.dir * reach;
            if ((prevFront - wallX) * (front - wallX) > 0.0f) continue;
            if (wall.top > wk.y - 24.0f * scale || wall.bottom < wk.y - 14.0f * scale) continue;
            if (wk.y - wall.top > frame.height * 0.7f) continue;
            if (Rand() % 100 >= 40) return false;
            wk.platIdx = -1;
            wk.wallIdx = w;
            const float gap = wk.y - static_cast<float>(wall.bottom);
            if (gap > 1.0f * scale) {
                const float vy = -std::sqrt(2.0f * gravity * (gap + 3.0f * scale));
                wk.action = WalkerAction::Fall;
                wk.vy = vy;
                wk.vx = (ClimbX(wall, wk.dir, scale) - wk.x) * gravity / -vy;
            } else {
                wk.action = WalkerAction::Climb;
                wk.x = ClimbX(wall, wk.dir, scale);
            }
            return true;
        }
        return false;
    };

    auto startFall = [&](Walker& wk, float vxScale, float vyScale) {
        wk.action = WalkerAction::Fall;
        wk.platIdx = -1;
        wk.wallIdx = -1;
        wk.vx = wk.dir * walkSpeed * vxScale;
        wk.vy = jumpVel * vyScale;
    };

    auto resumeWalk = [](Walker& wk) {
        wk.action = WalkerAction::Walk;
        wk.stateTimer = 1.2f + static_cast<float>(Rand() % 18) * 0.1f;
    };

    // Once its hands reach the top of the wall the walker hauls itself up and over in one
    // move, its feet reaching the top just as it is over the edge; stateTimer keeps how far
    // its feet still have to rise. It then stands on the window's edge or a ledge meeting the
    // wall's top, or with nothing there hops down the far side.
    const float handsUp = 12.0f * scale;
    auto mantleStep = [&](Walker& wk, const Wall& wall) {
        const float top = static_cast<float>(wall.top);
        // Clear of the 8-block edge margin, so it walks on instead of turning at the edge.
        const float landX = static_cast<float>(wall.x) + wk.dir * 11.0f * scale;
        const float rise = wk.y - top;
        if (rise > 0.5f) {
            const float k = (std::min)(1.0f, climbSpeed * 2.5f * dt / rise);
            wk.y -= rise * k;
            wk.x += (landX - wk.x) * k;
            wk.stateTimer = wk.y - top;
            return;
        }
        wk.y = top;
        wk.x = landX;
        wk.wallIdx = -1;
        int target = wall.platIdx;
        for (int p = 0; p < static_cast<int>(s.platforms.size()) && target < 0; ++p) {
            const IRect& r = s.platforms[p].rect;
            if (std::abs(r.top - wall.top) <= 6 * scale && landX >= r.left && landX <= r.right) target = p;
        }
        if (target < 0) {
            startFall(wk, 0.5f, 0.35f);
            return;
        }
        wk.platIdx = target;
        wk.y = static_cast<float>(s.platforms[target].rect.top);
        resumeWalk(wk);
    };

    // Cuts a door out of the screen at x on a platform top, asking the host for that piece of
    // the desktop; it opens once the copy is in.
    auto makeDoor = [&](float x, float y, bool hingeRight, float hold) -> int {
        Door door;
        door.id = s.nextDoorId++;
        door.rect = DoorRect(x, y, scale);
        door.hingeRight = hingeRight;
        door.hold = hold;
        door.ready = !data->canCopyDesktop;
        if (data->canCopyDesktop) data->desktopCopyRequests.push_back(door.rect);
        s.doors.push_back(std::move(door));
        return s.doors.back().id;
    };
    auto findDoor = [&](int id) -> const Door* {
        for (const Door& d : s.doors) {
            if (d.id == id) return &d;
        }
        return nullptr;
    };

    // A door just ahead, its near edge at the walker's outstretched hand and its hinge on the
    // far side, so the walker pulls it open toward itself.
    auto startDoor = [&](Walker& wk) -> bool {
        const IRect& plat = s.platforms[wk.platIdx].rect;
        const float doorX = wk.x + wk.dir * 11.0f * scale;
        if (doorX < plat.left + 7.0f * scale || doorX > plat.right - 7.0f * scale) return false;
        wk.doorId = makeDoor(doorX, static_cast<float>(plat.top), wk.dir > 0, 11.0f * scale / walkSpeed + 0.2f);
        wk.action = WalkerAction::DoorIn;
        wk.stateTimer = 1.0f;
        return true;
    };

    // Puts the walker behind a new door somewhere else, to step out once it has swung open.
    auto openExitDoor = [&](Walker& wk) {
        const int margin = 16 * scale;
        int pick = s.floorIdx;
        for (int tries = 0; tries < 6; ++tries) {
            const int p = Rand() % static_cast<int>(s.platforms.size());
            const IRect& r = s.platforms[p].rect;
            if (r.right - r.left > 2 * margin + 1) {
                pick = p;
                break;
            }
        }
        const IRect& r = s.platforms[pick].rect;
        const int span = (std::max)(1, r.right - r.left - 2 * margin);
        const int x = r.left + margin + Rand() % span;
        const int dir = (Rand() % 2) == 0 ? 1 : -1;
        wk.platIdx = pick;
        wk.x = static_cast<float>(x);
        wk.y = static_cast<float>(r.top);
        wk.dir = dir;
        wk.doorId = makeDoor(wk.x, wk.y, dir < 0, 12.0f * scale / walkSpeed + 0.3f);
        wk.action = WalkerAction::DoorOut;
    };

    // At the end of a window's top edge: a wall going down from that corner (the window's side
    // or a line in screen content) that the walker can hug from outside. It turns to face the
    // wall, swings over the edge and slides down.
    auto trySlide = [&](Walker& wk, const IRect& plat) -> bool {
        const int edgeX = wk.dir > 0 ? plat.right : plat.left;
        for (int w = 0; w < static_cast<int>(s.walls.size()); ++w) {
            const Wall& wall = s.walls[w];
            if (!(wk.dir > 0 ? wall.fromRight : wall.fromLeft)) continue;
            if (std::abs(wall.x - edgeX) > 4 * scale) continue;
            if (wall.top < plat.top - 4 * scale || wall.top > plat.top + 6 * scale) continue;
            if (wall.bottom - plat.top < 30 * scale) continue;
            wk.dir = -wk.dir;
            wk.platIdx = -1;
            wk.wallIdx = w;
            wk.vx = 0.0f;
            wk.vy = 0.0f;
            wk.action = WalkerAction::Slide;
            return true;
        }
        return false;
    };

    auto findChunk = [&](int id) -> Chunk* {
        for (Chunk& c : s.chunks) {
            if (c.id == id) return &c;
        }
        return nullptr;
    };

    // Reaches for the piece of screen just ahead, asking the host for a copy of it.
    auto startLift = [&](Walker& wk) -> bool {
        if (!data->canCopyDesktop || s.chunks.size() >= 4) return false;
        const IRect& plat = s.platforms[wk.platIdx].rect;
        const float x = wk.x + wk.dir * 10.0f * scale;
        if (x < plat.left + 7.0f * scale || x > plat.right - 7.0f * scale) return false;
        Chunk c;
        c.id = s.nextChunkId++;
        c.src = ChunkRect(x, static_cast<float>(plat.top), scale);
        c.at = c.src;
        data->desktopCopyRequests.push_back(c.src);
        s.chunks.push_back(std::move(c));
        wk.chunkId = s.chunks.back().id;
        wk.action = WalkerAction::Lift;
        wk.stateTimer = 0.0f;
        return true;
    };

    // Puts the piece down just ahead, on whatever it stands on, to fade away there.
    auto dropChunk = [&](Walker& wk) {
        if (Chunk* c = findChunk(wk.chunkId)) {
            if (wk.platIdx >= 0 && wk.action == WalkerAction::Carry) {
                const IRect& plat = s.platforms[wk.platIdx].rect;
                const float x = std::clamp(wk.x + wk.dir * 10.0f * scale, static_cast<float>(plat.left + 6 * scale),
                                           static_cast<float>(plat.right - 6 * scale));
                c->at = ChunkRect(x, static_cast<float>(plat.top), scale);
            }
            c->looseAge = 0.0f;
        }
        wk.chunkId = -1;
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
                if (!isFloor && edgeRoll < 30 && trySlide(wk, plat)) {
                    continue;
                } else if (!isFloor && edgeRoll < 60) {
                    wk.action = WalkerAction::Peek;
                    wk.stateTimer = 0.9f + static_cast<float>(Rand() % 6) * 0.1f;
                } else if (!isFloor && edgeRoll < 78) {
                    wk.action = WalkerAction::Sit;
                    wk.stateTimer = 1.6f + static_cast<float>(Rand() % 20) * 0.1f;
                } else {
                    wk.dir = -wk.dir;
                }
            } else if (wk.stateTimer <= 0.0f) {
                const int roll = Rand() % 100;
                if (roll < 18 && startDoor(wk)) {
                    continue;
                } else if (roll < 30 && startLift(wk)) {
                    continue;
                } else if (roll < 36 && tryJumpUp(wk)) {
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
        } else if (wk.action == WalkerAction::DoorIn) {
            const Door* door = findDoor(wk.doorId);
            if (!door) {
                resumeWalk(wk);
                continue;
            }
            if (!door->ready || door->age < DOOR_OPEN_S) {
                wk.stateTimer = 1.0f; // still pulling
                continue;
            }
            wk.stateTimer = 0.0f;
            const float doorX = static_cast<float>(door->rect.left + door->rect.right) * 0.5f;
            wk.x += wk.dir * walkSpeed * dt;
            if ((doorX - wk.x) * wk.dir <= 0.0f) {
                wk.x = doorX;
                wk.platIdx = -1;
                wk.action = WalkerAction::Inside;
                wk.stateTimer = DOOR_CLOSE_S + 0.6f;
            }
        } else if (wk.action == WalkerAction::Inside) {
            wk.stateTimer -= dt;
            if (wk.stateTimer <= 0.0f) openExitDoor(wk);
        } else if (wk.action == WalkerAction::DoorOut) {
            const Door* door = findDoor(wk.doorId);
            if (!door || (door->ready && door->age >= DOOR_OPEN_S * 0.8f)) resumeWalk(wk);
        } else if (wk.action == WalkerAction::Lift) {
            // stateTimer >= 0: reaching while the copy comes; < 0: raising it, counting up to 0.
            Chunk* c = findChunk(wk.chunkId);
            if (!c || (c->ready && c->px.empty()) || wk.platIdx < 0) {
                if (c) c->looseAge = CHUNK_FADE_S;
                wk.chunkId = -1;
                resumeWalk(wk);
                continue;
            }
            if (!c->ready) continue;
            if (wk.stateTimer >= 0.0f) wk.stateTimer = -CHUNK_LIFT_S;
            wk.stateTimer += dt;
            const float k = std::clamp(1.0f + wk.stateTimer / CHUNK_LIFT_S, 0.0f, 1.0f);
            const IRect head = CarryRect(wk.x, wk.y, scale);
            const auto mix = [k](int a, int b) { return a + static_cast<int>(std::lround((b - a) * k)); };
            c->at = { mix(c->src.left, head.left), mix(c->src.top, head.top), mix(c->src.right, head.right),
                      mix(c->src.bottom, head.bottom) };
            if (wk.stateTimer >= 0.0f) {
                wk.action = WalkerAction::Carry;
                wk.stateTimer = 3.0f + static_cast<float>(Rand() % 30) * 0.1f;
            }
        } else if (wk.action == WalkerAction::Carry) {
            if (wk.platIdx < 0 || wk.platIdx >= static_cast<int>(s.platforms.size())) {
                wk.action = WalkerAction::Fall;
                dropChunk(wk);
                continue;
            }
            const IRect& plat = s.platforms[wk.platIdx].rect;
            wk.x += wk.dir * walkSpeed * 0.8f * dt;
            wk.y = static_cast<float>(plat.top);
            const float margin = 8.0f * scale;
            if (wk.x <= plat.left + margin || wk.x >= plat.right - margin) {
                wk.x = std::clamp(wk.x, plat.left + margin, plat.right - margin);
                wk.dir = -wk.dir;
            }
            if (Chunk* c = findChunk(wk.chunkId)) c->at = CarryRect(wk.x, wk.y, scale);
            wk.stateTimer -= dt;
            if (wk.stateTimer <= 0.0f) {
                dropChunk(wk);
                resumeWalk(wk);
            }
        } else if (wk.action == WalkerAction::Slide) {
            if (wk.wallIdx < 0 || wk.wallIdx >= static_cast<int>(s.walls.size())) {
                wk.wallIdx = -1;
                wk.action = WalkerAction::Fall;
                continue;
            }
            const Wall& wall = s.walls[wk.wallIdx];
            // Swings out to hug the wall while it starts to slide, picking up speed.
            const float hugX = ClimbX(wall, wk.dir, scale);
            const float step = walkSpeed * 1.5f * dt;
            wk.x = std::abs(hugX - wk.x) <= step ? hugX : wk.x + (hugX > wk.x ? step : -step);
            wk.vy = (std::min)(wk.vy + gravity * 0.3f * dt, climbSpeed * 2.5f);
            const float prevY = wk.y;
            wk.y += wk.vy * dt;
            for (int p = 0; p < static_cast<int>(s.platforms.size()); ++p) {
                const IRect& plat = s.platforms[p].rect;
                if (wk.x >= plat.left && wk.x <= plat.right && prevY <= plat.top && wk.y >= plat.top) {
                    wk.y = static_cast<float>(plat.top);
                    wk.platIdx = p;
                    wk.wallIdx = -1;
                    wk.vy = 0.0f;
                    wk.dir = -wk.dir; // steps away from the wall
                    resumeWalk(wk);
                    break;
                }
            }
            if (wk.action == WalkerAction::Slide && wk.y >= static_cast<float>(wall.bottom)) {
                // Off the bottom of the wall: lets go and drops.
                wk.wallIdx = -1;
                wk.action = WalkerAction::Fall;
                wk.vx = -wk.dir * walkSpeed * 0.25f;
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
            wk.travel += climbSpeed * dt;
            if (wk.y - handsUp <= static_cast<float>(s.walls[wk.wallIdx].top)) {
                wk.action = WalkerAction::Mantle;
                wk.stateTimer = wk.y - static_cast<float>(s.walls[wk.wallIdx].top);
            }
        } else if (wk.action == WalkerAction::Mantle) {
            if (wk.wallIdx < 0 || wk.wallIdx >= static_cast<int>(s.walls.size())) {
                wk.wallIdx = -1;
                wk.action = WalkerAction::Fall;
                continue;
            }
            mantleStep(wk, s.walls[wk.wallIdx]);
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
            if (wk.wallIdx >= 0 && wk.vy >= 0.0f) {
                // Top of a jump at a wall: grab it.
                const Wall& wall = s.walls[wk.wallIdx];
                wk.action = WalkerAction::Climb;
                wk.x = ClimbX(wall, wk.dir, scale);
                wk.vx = 0.0f;
                wk.vy = 0.0f;
                continue;
            }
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

    // A walker that stopped holding its piece (knocked off its platform) lets it go where it is.
    for (Walker& wk : s.walkers) {
        if (wk.chunkId >= 0 && wk.action != WalkerAction::Lift && wk.action != WalkerAction::Carry) dropChunk(wk);
    }

    // Doors and pieces waiting for their bit of desktop take it when it arrives; copies nobody
    // waits for any more are dropped.
    for (Door& d : s.doors) {
        if (d.ready) continue;
        const size_t size = static_cast<size_t>(d.rect.right - d.rect.left) * (d.rect.bottom - d.rect.top);
        for (ScreenData::DesktopCopy& copy : data->desktopCopies) {
            if (copy.rect == d.rect && copy.px.size() == size) {
                d.leaf = std::move(copy.px);
                d.ready = true;
                break;
            }
        }
    }
    for (Chunk& c : s.chunks) {
        if (c.ready) continue;
        const size_t size = static_cast<size_t>(c.src.right - c.src.left) * (c.src.bottom - c.src.top);
        for (ScreenData::DesktopCopy& copy : data->desktopCopies) {
            if (copy.rect == c.src && copy.px.size() == size) {
                c.px = std::move(copy.px);
                c.ready = true;
                break;
            }
        }
    }
    data->desktopCopies.clear();
    for (size_t i = 0; i < s.chunks.size();) {
        Chunk& c = s.chunks[i];
        if (!c.ready) {
            c.waited += dt;
            c.ready = c.waited >= DOOR_WAIT_S;
        } else if (c.Lifted()) {
            c.holeAge += dt;
        }
        if (c.looseAge >= 0.0f) c.looseAge += dt;
        if (c.Done() || (c.looseAge >= CHUNK_FADE_S && !c.Lifted())) {
            s.chunks.erase(s.chunks.begin() + static_cast<ptrdiff_t>(i));
            continue;
        }
        ++i;
    }
    for (size_t i = 0; i < s.doors.size();) {
        Door& d = s.doors[i];
        if (!d.ready) {
            d.waited += dt;
            d.ready = d.waited >= DOOR_WAIT_S;
        } else {
            d.age += dt;
        }
        if (d.age >= d.Life()) {
            s.doors.erase(s.doors.begin() + static_cast<ptrdiff_t>(i));
            continue;
        }
        ++i;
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
    for (const Door& d : s.doors) {
        // The swinging leaf reaches past the cut in perspective.
        const IRect& r = d.rect;
        s.damage.Add({ r.left - 1, r.top - 3 * scale, r.right + 1, r.bottom + 2 * scale });
    }
    for (const Chunk& c : s.chunks) {
        if (!c.Lifted()) continue;
        s.damage.Add(c.src);
        s.damage.Add({ c.at.left - 1, c.at.top - 1, c.at.right + 1, c.at.bottom + 1 });
    }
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

    for (const Chunk& c : s.chunks) {
        if (c.Lifted()) DrawChunkHole(frame, c, scale);
    }
    for (const Door& d : s.doors) DrawDoor(frame, d, scale, timeSec);
    for (const Chunk& c : s.chunks) {
        if (c.Lifted() && c.looseAge >= 0.0f) DrawChunk(frame, c);
    }

    // Draw walkers
    const uint32_t outline = PremulARGB(215, 10, 12, 18);
    for (const Walker& wk : s.walkers) {
        uint8_t r = 0, g = 0, b = 0;
        WalkerColor(wk.colorIdx, timeSec, r, g, b);
        // A piece held up goes under the hands gripping it.
        if (const Chunk* c = wk.chunkId >= 0 ? findChunk(wk.chunkId) : nullptr; c && c->Lifted()) DrawChunk(frame, *c);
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
