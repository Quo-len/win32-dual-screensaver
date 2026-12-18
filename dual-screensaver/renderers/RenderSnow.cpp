#include "ScreensaverRegistry.h"
#include "ScreenData.h"
#include "Overlay.h"
#include "Clock.h"
#include "Random.h"
#include "settings/SnowSettings.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace {

constexpr int SNOW_ID = 49;
constexpr int MAX_FLAKES = 96;
constexpr int MAX_CLUMPS = 180;
constexpr float PI_F = 3.14159265358979323846f;
constexpr float TWO_PI_F = 6.28318530717958647692f;

struct RgbColor {
    uint8_t r = 0;
    uint8_t g = 0;
    uint8_t b = 0;
};

struct SnowPalette {
    RgbColor rib;
    RgbColor plate;
    RgbColor plateAlt;
    RgbColor shadow;
    RgbColor driftTop;
    RgbColor driftBase;
};

SnowPalette MakeSnowPalette(int style) {
    switch (style) {
    case SNOW_STYLE_ICE_BLUE:
        return {
            { 230, 248, 255 }, // rib
            { 135, 205, 250 }, // plate
            { 170, 228, 255 }, // plateAlt
            { 12, 26, 48 },    // shadow
            { 234, 247, 255 }, // driftTop
            { 168, 206, 238 }  // driftBase
        };
    case SNOW_STYLE_WARM_GLOW:
        return {
            { 255, 250, 240 },
            { 245, 220, 185 },
            { 255, 236, 210 },
            { 28, 22, 18 },
            { 252, 247, 238 },
            { 218, 204, 188 }
        };
    case SNOW_STYLE_AURORA:
        return {
            { 238, 255, 252 },
            { 120, 238, 220 },
            { 195, 160, 255 },
            { 16, 20, 42 },
            { 232, 250, 248 },
            { 168, 198, 228 }
        };
    case SNOW_STYLE_FROST:
    default:
        return {
            { 248, 252, 255 },
            { 195, 224, 248 },
            { 218, 236, 252 },
            { 14, 22, 36 },
            { 244, 250, 255 },
            { 192, 214, 235 }
        };
    }
}

struct Snowflake {
    bool active = false;
    bool melting = false;
    float x = 0.0f;
    float y = 0.0f;
    float vx = 0.0f;
    float vy = 0.0f;
    float radius = 20.0f;     // crystal radius in sprite pixels
    float drawScale = 1.0f;
    float depth = 1.0f;       // 0.25 (far) .. 1.0 (near hero crystal)

    float angle = 0.0f;
    float spinVel = 0.0f;
    float tiltPhase = 0.0f;
    float tiltSpeed = 0.0f;
    float swayPhase = 0.0f;
    float swayFreq = 1.0f;
    float swayAmp = 18.0f;
    float meltProgress = 0.0f;

    int spriteSize = 0;
    std::vector<uint32_t> sprite; // unique baked 6-fold crystal (premultiplied ARGB)
};

struct SnowClump {
    bool active = false;
    float x = 0.0f;
    float y = 0.0f;
    float vx = 0.0f;
    float vy = 0.0f;
    float radius = 2.5f;
    float life = 0.0f;
};

struct SnowSurface {
    int x0 = 0;
    int x1 = 0;
    int y = 0;
    bool isFloor = false;
    uint64_t owner = 0;
    int ownerLeft = 0;
    int maxH = 0;
    std::vector<float> h; // size = x1 - x0

    IRect Bounds() const {
        if (maxH <= 0 || x1 <= x0) return {};
        return { x0 - 2, y - maxH - 3, x1 + 2, y + 2 };
    }
};

struct SnowState {
    std::vector<Snowflake> flakes;
    std::vector<SnowClump> clumps;
    std::vector<SnowSurface> surfaces;
    std::vector<uint8_t> scratchRib;
    std::vector<uint8_t> scratchPlate;
    std::vector<uint8_t> scratchTmp;
    std::vector<uint8_t> scratchBlur;

    OverlayDamage damage;
    uint64_t lastTick = 0;
    float windTime = 0.0f;
    float currentWind = 0.0f;
    int lastW = 0;
    int lastH = 0;
    int lastPlatformsVersion = -1;
    int lastStyle = -1;
    float lastSizeSetting = -1.0f;
    bool initialized = false;
};

inline int RandRange(int lo, int hi) {
    if (hi <= lo) return lo;
    return lo + static_cast<int>(Rand() % static_cast<uint32_t>(hi - lo + 1));
}

inline float Rand01() {
    return static_cast<float>(Rand() & 0xFFFFu) / 65535.0f;
}

inline float RandRangeF(float lo, float hi) {
    return lo + (hi - lo) * Rand01();
}

// Rasterizes a soft anti-aliased capsule segment into an alpha field using max-blending
void DrawAlphaCapsule(uint8_t* buf, int S, float x0, float y0, float x1, float y1,
                      float r0, float r1, uint8_t peakA) {
    if (peakA == 0) return;
    const float maxR = (std::max)(r0, r1) + 1.2f;
    const int bx0 = (std::max)(0, static_cast<int>(std::floor((std::min)(x0, x1) - maxR)));
    const int bx1 = (std::min)(S - 1, static_cast<int>(std::ceil((std::max)(x0, x1) + maxR)));
    const int by0 = (std::max)(0, static_cast<int>(std::floor((std::min)(y0, y1) - maxR)));
    const int by1 = (std::min)(S - 1, static_cast<int>(std::ceil((std::max)(y0, y1) + maxR)));
    if (bx0 > bx1 || by0 > by1) return;

    const float dx = x1 - x0;
    const float dy = y1 - y0;
    const float lenSq = dx * dx + dy * dy;
    const float invLenSq = (lenSq > 1e-4f) ? (1.0f / lenSq) : 0.0f;

    for (int py = by0; py <= by1; ++py) {
        const float fy = static_cast<float>(py) + 0.5f - y0;
        uint8_t* row = buf + py * S;
        for (int px = bx0; px <= bx1; ++px) {
            const float fx = static_cast<float>(px) + 0.5f - x0;
            const float t = (invLenSq > 0.0f) ? std::clamp((fx * dx + fy * dy) * invLenSq, 0.0f, 1.0f) : 0.0f;
            const float cx = dx * t - fx;
            const float cy = dy * t - fy;
            const float dist = std::sqrt(cx * cx + cy * cy);
            const float rad = r0 + (r1 - r0) * t;
            const float cov = (rad + 0.55f - dist) / 1.05f;
            if (cov > 0.0f) {
                const uint8_t a = static_cast<uint8_t>(std::lround(static_cast<float>(peakA) * (std::min)(1.0f, cov)));
                if (a > row[px]) row[px] = a;
            }
        }
    }
}

// Rasterizes a diamond/kite petal membrane along segment (x0, y0) -> (x1, y1)
void DrawDiamondPetal(uint8_t* plateBuf, uint8_t* ribBuf, int S,
                      float x0, float y0, float x1, float y1,
                      float maxHalfW, float peakPos, uint8_t fillA, uint8_t rimA) {
    const float pad = maxHalfW + 1.5f;
    const int bx0 = (std::max)(0, static_cast<int>(std::floor((std::min)(x0, x1) - pad)));
    const int bx1 = (std::min)(S - 1, static_cast<int>(std::ceil((std::max)(x0, x1) + pad)));
    const int by0 = (std::max)(0, static_cast<int>(std::floor((std::min)(y0, y1) - pad)));
    const int by1 = (std::min)(S - 1, static_cast<int>(std::ceil((std::max)(y0, y1) + pad)));

    const float dx = x1 - x0;
    const float dy = y1 - y0;
    const float len = std::sqrt(dx * dx + dy * dy);
    if (len < 1.0f) return;
    const float ux = dx / len;
    const float uy = dy / len;

    for (int py = by0; py <= by1; ++py) {
        const float fy = static_cast<float>(py) + 0.5f - y0;
        for (int px = bx0; px <= bx1; ++px) {
            const float fx = static_cast<float>(px) + 0.5f - x0;
            const float s = fx * ux + fy * uy;
            if (s < -0.6f || s > len + 0.6f) continue;
            const float p = std::abs(-fx * uy + fy * ux);
            const float t = std::clamp(s / len, 0.0f, 1.0f);
            const float prof = (t <= peakPos)
                ? (t / (std::max)(0.05f, peakPos))
                : ((1.0f - t) / (std::max)(0.05f, 1.0f - peakPos));
            const float hw = maxHalfW * prof;
            const float sd = p - hw;
            if (sd < 0.6f && fillA > 0) {
                const float cov = std::clamp((0.6f - sd) / 1.1f, 0.0f, 1.0f);
                const uint8_t a = static_cast<uint8_t>(std::lround(static_cast<float>(fillA) * cov));
                if (a > plateBuf[py * S + px]) plateBuf[py * S + px] = a;
            }
            if (std::abs(sd) < 0.85f && rimA > 0 && t > 0.04f && t < 0.98f) {
                const float cov = std::clamp((0.85f - std::abs(sd)) / 0.85f, 0.0f, 1.0f);
                const uint8_t a = static_cast<uint8_t>(std::lround(static_cast<float>(rimA) * cov));
                if (a > ribBuf[py * S + px]) ribBuf[py * S + px] = a;
            }
        }
    }
}

// Rasterizes a crisp regular hexagonal ice plate (solid or hollow ring) with faceted rim
void DrawHexPlate(uint8_t* plateBuf, uint8_t* ribBuf, int S,
                  float cx, float cy, float apothem, float innerApothem,
                  float rot, uint8_t fillA, uint8_t rimA) {
    if (apothem < 1.2f) return;
    const float bound = apothem * 1.22f + 2.0f;
    const int bx0 = (std::max)(0, static_cast<int>(std::floor(cx - bound)));
    const int bx1 = (std::min)(S - 1, static_cast<int>(std::ceil(cx + bound)));
    const int by0 = (std::max)(0, static_cast<int>(std::floor(cy - bound)));
    const int by1 = (std::min)(S - 1, static_cast<int>(std::ceil(cy + bound)));

    float nx[3], ny[3];
    for (int k = 0; k < 3; ++k) {
        const float a = rot + static_cast<float>(k) * (PI_F / 3.0f);
        nx[k] = std::cos(a);
        ny[k] = std::sin(a);
    }

    for (int py = by0; py <= by1; ++py) {
        const float dy = static_cast<float>(py) + 0.5f - cy;
        for (int px = bx0; px <= bx1; ++px) {
            const float dx = static_cast<float>(px) + 0.5f - cx;
            const float d0 = std::abs(dx * nx[0] + dy * ny[0]);
            const float d1 = std::abs(dx * nx[1] + dy * ny[1]);
            const float d2 = std::abs(dx * nx[2] + dy * ny[2]);
            const float hDist = (std::max)(d0, (std::max)(d1, d2));

            if (fillA > 0 && hDist < apothem + 0.55f && hDist > innerApothem - 0.55f) {
                const float cOuter = std::clamp((apothem + 0.55f - hDist) / 1.05f, 0.0f, 1.0f);
                const float cInner = (innerApothem > 0.5f)
                    ? std::clamp((hDist - (innerApothem - 0.55f)) / 1.05f, 0.0f, 1.0f)
                    : 1.0f;
                const uint8_t a = static_cast<uint8_t>(std::lround(static_cast<float>(fillA) * cOuter * cInner));
                if (a > plateBuf[py * S + px]) plateBuf[py * S + px] = a;
            }
            if (rimA > 0) {
                const float edgeDist = std::abs(hDist - apothem);
                if (edgeDist < 0.85f) {
                    const uint8_t a = static_cast<uint8_t>(std::lround(static_cast<float>(rimA) * (1.0f - edgeDist / 0.85f)));
                    if (a > ribBuf[py * S + px]) ribBuf[py * S + px] = a;
                }
                if (innerApothem > 1.5f) {
                    const float inDist = std::abs(hDist - innerApothem);
                    if (inDist < 0.80f) {
                        const uint8_t a = static_cast<uint8_t>(std::lround(static_cast<float>(rimA) * 0.85f * (1.0f - inDist / 0.80f)));
                        if (a > ribBuf[py * S + px]) ribBuf[py * S + px] = a;
                    }
                }
            }
        }
    }
}

// Procedurally generates a brand-new unique 6-fold (or 12-fold) snow crystal into flake.sprite
void BakeUniqueCrystal(Snowflake& f, SnowState& s, const SnowPalette& pal, bool aurora) {
    const float R = f.radius;
    const int halfS = static_cast<int>(std::ceil(R)) + 5;
    const int S = halfS * 2;
    f.spriteSize = S;

    const size_t total = static_cast<size_t>(S) * S;
    s.scratchRib.assign(total, 0);
    s.scratchPlate.assign(total, 0);
    s.scratchTmp.assign(total, 0);
    s.scratchBlur.assign(total, 0);
    f.sprite.assign(total, 0);

    const float cx = static_cast<float>(halfS);
    const float cy = static_cast<float>(halfS);

    // Small background flakes get a crisp miniature 6-fold crystal
    if (R < 10.5f) {
        const float coreR = R * RandRangeF(0.22f, 0.42f);
        const bool hasMiniHex = (Rand() % 2) == 0;
        const float branchAt = RandRangeF(0.45f, 0.68f);
        const float branchLen = R * RandRangeF(0.24f, 0.42f);
        if (hasMiniHex) {
            DrawHexPlate(s.scratchPlate.data(), s.scratchRib.data(), S, cx, cy, coreR, 0.0f, PI_F / 6.0f, 150, 210);
        }
        for (int k = 0; k < 6; ++k) {
            const float ang = static_cast<float>(k) * (PI_F / 3.0f);
            const float c = std::cos(ang);
            const float sn = std::sin(ang);
            DrawAlphaCapsule(s.scratchRib.data(), S, cx, cy, cx + c * R, cy + sn * R, 0.65f, 0.40f, 235);
            const float bx = cx + c * (R * branchAt);
            const float by = cy + sn * (R * branchAt);
            for (int side = -1; side <= 1; side += 2) {
                const float ba = ang + static_cast<float>(side) * (PI_F / 3.0f);
                DrawAlphaCapsule(s.scratchRib.data(), S, bx, by,
                                 bx + std::cos(ba) * branchLen, by + std::sin(ba) * branchLen,
                                 0.50f, 0.35f, 205);
            }
        }
    } else {
        // Rich unique hero crystal genome (every call to Rand() stored in named locals first)
        const int archetype = RandRange(0, 5); // 0=Dendrite, 1=SectoredPlate, 2=BroadFlower, 3=CrownStar, 4=HexWheel, 5=FiligreeLace
        const float spineW0 = RandRangeF(0.85f, 1.45f);
        const float spineW1 = RandRangeF(0.48f, 0.90f);
        const int numHexPlates = (archetype == 1 || archetype == 4) ? RandRange(2, 3) : RandRange(1, 2);
        const int tipStyle = RandRange(0, 3); // 0=needle, 1=forked V, 2=mini hex cap, 3=diamond tip
        const bool hasPetal = (archetype == 1 || archetype == 2) || ((Rand() % 100) < 38);
        const bool hasInnerWeb = (archetype == 5 || archetype == 4) || ((Rand() % 100) < 48);
        const bool hasTwin12 = (archetype == 3) ? ((Rand() % 100) < 45) : ((Rand() % 100) < 16);

        // 1. Concentric hexagonal ice core plates / rings
        float prevHex = 0.0f;
        for (int h = 0; h < numHexPlates; ++h) {
            const float fracLo = (h == 0) ? 0.13f : ((h == 1) ? 0.28f : 0.46f);
            const float fracHi = (h == 0) ? 0.25f : ((h == 1) ? 0.43f : 0.62f);
            const float hexR = R * RandRangeF(fracLo, fracHi);
            const bool hollow = (h > 0) && ((Rand() % 3) != 0);
            const float innerR = hollow ? (std::max)(prevHex + 1.2f, hexR * RandRangeF(0.60f, 0.80f)) : 0.0f;
            const float rot = ((Rand() % 3) == 0) ? 0.0f : (PI_F / 6.0f);
            const uint8_t fillA = static_cast<uint8_t>(RandRange(105, 175));
            const uint8_t rimA = static_cast<uint8_t>(RandRange(195, 245));
            DrawHexPlate(s.scratchPlate.data(), s.scratchRib.data(), S, cx, cy, hexR, innerR, rot, fillA, rimA);
            prevHex = hexR;
        }

        // 2. Optional broad diamond/lanceolate arm petals
        float petalS0 = R * RandRangeF(0.12f, 0.28f);
        float petalS1 = R * RandRangeF(0.68f, 0.96f);
        float petalW = R * ((archetype == 2) ? RandRangeF(0.12f, 0.19f) : RandRangeF(0.07f, 0.13f));
        float petalPeak = RandRangeF(0.38f, 0.68f);
        uint8_t petalFillA = static_cast<uint8_t>(RandRange(95, 160));

        // 3. Branch stations along primary spine
        const int numStations = (archetype == 0 || archetype == 5) ? RandRange(4, 6) : RandRange(3, 5);
        const int envKind = RandRange(0, 3); // 0=fern taper, 1=diamond bell, 2=outer crown, 3=alternating lace
        struct BranchSpec {
            float posFrac = 0.0f;
            float len = 0.0f;
            float width = 0.6f;
            bool hasSubTwigs = false;
            float subAt = 0.55f;
            float subLen = 0.0f;
            bool hasTipBead = false;
            bool hasPlate = false;
        };
        std::vector<BranchSpec> branches(numStations);
        for (int i = 0; i < numStations; ++i) {
            const float u = static_cast<float>(i) / static_cast<float>((std::max)(1, numStations - 1));
            const float jitter = RandRangeF(-0.03f, 0.03f);
            const float pos = std::clamp(0.22f + u * 0.64f + jitter, 0.18f, 0.89f);

            float env = 1.0f;
            if (envKind == 0) {
                env = 1.05f - 0.68f * u; // fern pine
            } else if (envKind == 1) {
                env = 0.35f + 0.80f * std::sin(u * PI_F); // stellar diamond
            } else if (envKind == 2) {
                env = (u > 0.55f) ? (0.75f + 0.35f * std::sin((u - 0.4f) * 2.2f)) : (0.35f + 0.35f * u); // crown
            } else {
                env = ((i % 2) == 0) ? (0.85f - 0.25f * u) : (0.42f + 0.15f * u); // alternating lace
            }

            BranchSpec bs;
            bs.posFrac = pos;
            const float rawLen = R * RandRangeF(0.24f, 0.46f) * env;
            // Keep branch tip inside radius R * 0.98
            const float maxAllowed = (R * 0.98f - pos * R * 0.55f);
            bs.len = std::clamp(rawLen, 2.2f, (std::max)(2.5f, maxAllowed));
            bs.width = std::clamp(spineW0 * RandRangeF(0.55f, 0.82f), 0.48f, 1.05f);
            bs.hasSubTwigs = (bs.len >= 6.5f) && ((Rand() % 100) < 62);
            bs.subAt = RandRangeF(0.42f, 0.66f);
            bs.subLen = bs.len * RandRangeF(0.32f, 0.52f);
            bs.hasTipBead = (bs.len >= 5.0f) && ((Rand() % 100) < 28);
            bs.hasPlate = (archetype == 1 || archetype == 2) && (bs.len >= 5.5f) && ((Rand() % 100) < 42);
            branches[i] = bs;
        }

        // Inner webbing parameters
        const float webFrac1 = RandRangeF(0.28f, 0.44f);
        const float webFrac2 = RandRangeF(0.48f, 0.66f);
        const bool twoWebs = hasInnerWeb && ((Rand() % 2) == 0);
        const float webIndent = RandRangeF(0.72f, 1.12f); // <1 curves inward, >1 points outward

        // Tip parameters
        const float tipForkLen = R * RandRangeF(0.12f, 0.22f);
        const float tipHexR = R * RandRangeF(0.08f, 0.14f);

        // Twin 12-arm secondary star parameters
        const float twinR = R * RandRangeF(0.48f, 0.76f);
        const float twinTwigAt = RandRangeF(0.55f, 0.75f);
        const float twinTwigLen = twinR * RandRangeF(0.22f, 0.36f);

        // Stamp all 6 symmetric arms
        for (int k = 0; k < 6; ++k) {
            const float ang = static_cast<float>(k) * (PI_F / 3.0f);
            const float c = std::cos(ang);
            const float sn = std::sin(ang);

            if (hasPetal) {
                DrawDiamondPetal(
                    s.scratchPlate.data(), s.scratchRib.data(), S,
                    cx + c * petalS0, cy + sn * petalS0,
                    cx + c * petalS1, cy + sn * petalS1,
                    petalW, petalPeak, petalFillA, 185);
            }

            // Primary spine
            DrawAlphaCapsule(s.scratchRib.data(), S, cx, cy, cx + c * R, cy + sn * R, spineW0, spineW1, 252);

            // Inner filigree webbing between arm k and arm (k + 1)
            if (hasInnerWeb) {
                const float nextAng = static_cast<float>(k + 1) * (PI_F / 3.0f);
                const float midAng = ang + (PI_F / 6.0f);
                auto drawBridge = [&](float wf) {
                    const float ax = cx + c * (R * wf);
                    const float ay = cy + sn * (R * wf);
                    const float bx = cx + std::cos(nextAng) * (R * wf);
                    const float by = cy + std::sin(nextAng) * (R * wf);
                    const float mx = cx + std::cos(midAng) * (R * wf * 0.866f * webIndent);
                    const float my = cy + std::sin(midAng) * (R * wf * 0.866f * webIndent);
                    DrawAlphaCapsule(s.scratchRib.data(), S, ax, ay, mx, my, 0.58f, 0.52f, 200);
                    DrawAlphaCapsule(s.scratchRib.data(), S, mx, my, bx, by, 0.52f, 0.58f, 200);
                };
                drawBridge(webFrac1);
                if (twoWebs) drawBridge(webFrac2);
            }

            // Arm tip decoration
            const float tx = cx + c * R;
            const float ty = cy + sn * R;
            if (tipStyle == 1) {
                for (int side = -1; side <= 1; side += 2) {
                    const float fa = ang + static_cast<float>(side) * (PI_F / 3.0f);
                    const float rootX = cx + c * (R - tipForkLen * 0.65f);
                    const float rootY = cy + sn * (R - tipForkLen * 0.65f);
                    DrawAlphaCapsule(s.scratchRib.data(), S, rootX, rootY,
                                     rootX + std::cos(fa) * tipForkLen, rootY + std::sin(fa) * tipForkLen,
                                     spineW1, 0.42f, 235);
                }
            } else if (tipStyle == 2) {
                DrawHexPlate(s.scratchPlate.data(), s.scratchRib.data(), S,
                             cx + c * (R - tipHexR * 0.5f), cy + sn * (R - tipHexR * 0.5f),
                             tipHexR, 0.0f, ang, 150, 235);
            } else if (tipStyle == 3) {
                DrawDiamondPetal(s.scratchPlate.data(), s.scratchRib.data(), S,
                                 cx + c * (R * 0.76f), cy + sn * (R * 0.76f),
                                 tx, ty, R * 0.075f, 0.45f, 155, 225);
            }

            // Secondary branches + tertiary twigs
            for (const BranchSpec& bs : branches) {
                const float bx = cx + c * (R * bs.posFrac);
                const float by = cy + sn * (R * bs.posFrac);
                for (int side = -1; side <= 1; side += 2) {
                    const float ba = ang + static_cast<float>(side) * (PI_F / 3.0f);
                    const float bc = std::cos(ba);
                    const float bsn = std::sin(ba);
                    const float ex = bx + bc * bs.len;
                    const float ey = by + bsn * bs.len;

                    if (bs.hasPlate) {
                        DrawDiamondPetal(s.scratchPlate.data(), s.scratchRib.data(), S,
                                         bx, by, ex, ey, bs.len * 0.22f, 0.55f, 125, 190);
                    }
                    DrawAlphaCapsule(s.scratchRib.data(), S, bx, by, ex, ey, bs.width, bs.width * 0.58f, 238);

                    if (bs.hasSubTwigs) {
                        const float sx = bx + bc * (bs.len * bs.subAt);
                        const float sy = by + bsn * (bs.len * bs.subAt);
                        for (int tSide = -1; tSide <= 1; tSide += 2) {
                            const float ta = ba + static_cast<float>(tSide) * (PI_F / 3.0f);
                            DrawAlphaCapsule(s.scratchRib.data(), S, sx, sy,
                                             sx + std::cos(ta) * bs.subLen, sy + std::sin(ta) * bs.subLen,
                                             0.52f, 0.36f, 205);
                        }
                    }
                    if (bs.hasTipBead) {
                        DrawAlphaCapsule(s.scratchRib.data(), S, ex, ey, ex, ey, bs.width * 1.25f, bs.width * 1.25f, 245);
                    }
                }
            }

            // Optional 12-branched secondary star arm at +30 degrees
            if (hasTwin12) {
                const float tang = ang + (PI_F / 6.0f);
                const float tc = std::cos(tang);
                const float tsn = std::sin(tang);
                DrawAlphaCapsule(s.scratchRib.data(), S, cx, cy, cx + tc * twinR, cy + tsn * twinR,
                                 spineW0 * 0.72f, 0.42f, 220);
                const float tbx = cx + tc * (twinR * twinTwigAt);
                const float tby = cy + tsn * (twinR * twinTwigAt);
                for (int side = -1; side <= 1; side += 2) {
                    const float ba = tang + static_cast<float>(side) * (PI_F / 3.0f);
                    DrawAlphaCapsule(s.scratchRib.data(), S, tbx, tby,
                                     tbx + std::cos(ba) * twinTwigLen, tby + std::sin(ba) * twinTwigLen,
                                     0.50f, 0.35f, 195);
                }
            }
        }

        // Bright center star hub glint
        DrawAlphaCapsule(s.scratchRib.data(), S, cx, cy, cx, cy, spineW0 * 1.5f, spineW0 * 1.5f, 255);
    }

    // Separable 5-tap contrast halo blur: [1, 3, 4, 3, 1] / 12
    for (int y = 0; y < S; ++y) {
        const int rowOff = y * S;
        for (int x = 0; x < S; ++x) {
            int sum = 0;
            static constexpr int kW[5] = { 1, 3, 4, 3, 1 };
            for (int k = -2; k <= 2; ++k) {
                const int xx = std::clamp(x + k, 0, S - 1);
                const int srcV = (std::max)(static_cast<int>(s.scratchRib[rowOff + xx]),
                                            static_cast<int>(s.scratchPlate[rowOff + xx]) * 3 / 4);
                sum += srcV * kW[k + 2];
            }
            s.scratchTmp[rowOff + x] = static_cast<uint8_t>(sum / 12);
        }
    }
    for (int y = 0; y < S; ++y) {
        for (int x = 0; x < S; ++x) {
            int sum = 0;
            static constexpr int kW[5] = { 1, 3, 4, 3, 1 };
            for (int k = -2; k <= 2; ++k) {
                const int yy = std::clamp(y + k, 0, S - 1);
                sum += static_cast<int>(s.scratchTmp[yy * S + x]) * kW[k + 2];
            }
            s.scratchBlur[y * S + x] = static_cast<uint8_t>(sum / 12);
        }
    }

    // Composite shadow halo -> translucent ice plate -> structural crystal ribs -> pure white prism glints
    const float invR = 1.0f / (std::max)(1.0f, R);
    for (int y = 0; y < S; ++y) {
        const float dy = static_cast<float>(y) + 0.5f - cy;
        for (int x = 0; x < S; ++x) {
            const size_t idx = static_cast<size_t>(y) * S + x;
            const uint8_t blur = s.scratchBlur[idx];
            const uint8_t plate = s.scratchPlate[idx];
            const uint8_t rib = s.scratchRib[idx];
            if ((blur | plate | rib) == 0) continue;

            uint32_t dst = 0;
            if (blur > 0) {
                const uint8_t sa = static_cast<uint8_t>((static_cast<int>(blur) * 105) / 255);
                if (sa > 0) {
                    BlendPremul(dst, PremulARGB(sa, pal.shadow.r, pal.shadow.g, pal.shadow.b));
                }
            }
            if (plate > 0) {
                RgbColor pc = pal.plate;
                if (aurora) {
                    const float dx = static_cast<float>(x) + 0.5f - cx;
                    const float t = std::clamp(std::sqrt(dx * dx + dy * dy) * invR, 0.0f, 1.0f);
                    pc.r = static_cast<uint8_t>(pal.plate.r + (pal.plateAlt.r - pal.plate.r) * t);
                    pc.g = static_cast<uint8_t>(pal.plate.g + (pal.plateAlt.g - pal.plate.g) * t);
                    pc.b = static_cast<uint8_t>(pal.plate.b + (pal.plateAlt.b - pal.plate.b) * t);
                }
                const uint8_t pa = static_cast<uint8_t>((static_cast<int>(plate) * 145) / 255);
                BlendPremul(dst, PremulARGB(pa, pc.r, pc.g, pc.b));
            }
            if (rib > 0) {
                const uint8_t ra = static_cast<uint8_t>((static_cast<int>(rib) * 245) / 255);
                BlendPremul(dst, PremulARGB(ra, pal.rib.r, pal.rib.g, pal.rib.b));
                if (rib > 190) {
                    const uint8_t ga = static_cast<uint8_t>((static_cast<int>(rib - 190) * 220) / 65);
                    BlendPremul(dst, PremulARGB(ga, 255, 255, 255));
                }
            }
            f.sprite[idx] = dst;
        }
    }
}

void SpawnSnowflake(Snowflake& f, SnowState& s, const SnowPalette& pal, int frameW, int frameH, bool initialSpread) {
    const float resScale = std::clamp(static_cast<float>(frameH) / 1080.0f, 0.45f, 2.2f);
    const float sizeMult = std::clamp(g_SnowFlakeSize, 0.4f, 2.2f);

    // ~72% big showcase unique crystals, ~28% smaller depth parallax crystals
    const bool isHero = (Rand() % 100) < 72;
    const float depth = isHero ? RandRangeF(0.55f, 1.0f) : RandRangeF(0.24f, 0.48f);
    const float rawRadius = isHero
        ? (RandRangeF(15.0f, 34.0f) * (0.70f + 0.45f * depth))
        : RandRangeF(5.5f, 10.0f);

    f.active = true;
    f.melting = false;
    f.meltProgress = 0.0f;
    f.depth = depth;
    f.radius = std::clamp(rawRadius * resScale * sizeMult, 4.5f, 74.0f);
    f.drawScale = 1.0f;

    BakeUniqueCrystal(f, s, pal, g_SnowStyle == SNOW_STYLE_AURORA);

    const int margin = static_cast<int>(std::ceil(f.radius)) + 20;
    f.x = static_cast<float>(RandRange(-margin, frameW + margin));
    if (initialSpread) {
        f.y = static_cast<float>(RandRange(-margin, (std::max)(10, frameH - 30)));
    } else {
        f.y = -static_cast<float>(RandRange(static_cast<int>(std::ceil(f.radius)) + 4,
                                            static_cast<int>(std::ceil(f.radius)) + 75));
    }

    f.vy = (32.0f + 46.0f * depth) * resScale;
    f.vx = 0.0f;
    f.angle = Rand01() * TWO_PI_F;
    const float spinDir = ((Rand() % 2) == 0) ? 1.0f : -1.0f;
    f.spinVel = spinDir * RandRangeF(0.18f, 0.85f);
    f.tiltPhase = Rand01() * TWO_PI_F;
    f.tiltSpeed = RandRangeF(0.9f, 2.2f);
    f.swayPhase = Rand01() * TWO_PI_F;
    f.swayFreq = RandRangeF(0.75f, 1.65f);
    f.swayAmp = RandRangeF(12.0f, 34.0f) * depth * resScale;
}

int FlakeScreenBoxRadius(const Snowflake& f) {
    return static_cast<int>(std::ceil(static_cast<float>(f.spriteSize) * 0.52f * f.drawScale)) + 2;
}

void SpawnClump(SnowState& s, float x, float y, float vx, float vy, float radius) {
    for (SnowClump& c : s.clumps) {
        if (!c.active) {
            c.active = true;
            c.x = x;
            c.y = y;
            c.vx = vx;
            c.vy = vy;
            c.radius = radius;
            c.life = 0.0f;
            return;
        }
    }
}

void DepositSnowOnSurface(SnowState& s, SnowSurface& surf, float worldX, float amount, float spreadR, float maxDriftPx) {
    const int w = surf.x1 - surf.x0;
    if (w < 8 || amount <= 0.01f) return;

    const int center = static_cast<int>(std::lround(worldX)) - surf.x0;
    const int rad = std::clamp(static_cast<int>(std::ceil(spreadR)), 4, 32);
    const int i0 = (std::max)(0, center - rad);
    const int i1 = (std::min)(w - 1, center + rad);
    if (i0 > i1) return;

    for (int i = i0; i <= i1; ++i) {
        const float u = static_cast<float>(i - center) / static_cast<float>(rad + 1);
        const float bell = 0.5f * (1.0f + std::cos(u * PI_F));
        surf.h[i] = (std::min)(maxDriftPx, surf.h[i] + amount * bell);
    }

    // Local 3-pass smoothing & angle-of-repose relaxation
    const int s0 = (std::max)(1, i0 - 6);
    const int s1 = (std::min)(w - 2, i1 + 6);
    for (int pass = 0; pass < 3; ++pass) {
        for (int i = s0; i <= s1; ++i) {
            surf.h[i] = 0.22f * surf.h[i - 1] + 0.56f * surf.h[i] + 0.22f * surf.h[i + 1];
        }
    }

    // Window corner overhang & spilling off edges
    if (!surf.isFloor) {
        const int edgeBand = (std::min)(10, w / 4);
        // Left corner spill
        if (i0 < edgeBand) {
            float excess = 0.0f;
            for (int i = 0; i < edgeBand; ++i) {
                const float cap = 2.5f + (static_cast<float>(i) / static_cast<float>((std::max)(1, edgeBand))) * (maxDriftPx * 0.68f);
                if (surf.h[i] > cap) {
                    excess += (surf.h[i] - cap);
                    surf.h[i] = cap;
                }
            }
            if (excess > 1.6f) {
                const int drops = (std::min)(4, 1 + static_cast<int>(excess * 0.45f));
                for (int d = 0; d < drops; ++d) {
                    const float vx = -RandRangeF(10.0f, 34.0f) + s.currentWind * 0.2f;
                    const float vy = RandRangeF(12.0f, 42.0f);
                    const float cr = RandRangeF(1.8f, 3.4f);
                    SpawnClump(s, static_cast<float>(surf.x0 - 2), static_cast<float>(surf.y - 2), vx, vy, cr);
                }
            }
        }
        // Right corner spill
        if (i1 >= w - edgeBand) {
            float excess = 0.0f;
            for (int i = 0; i < edgeBand; ++i) {
                const int idx = w - 1 - i;
                const float cap = 2.5f + (static_cast<float>(i) / static_cast<float>((std::max)(1, edgeBand))) * (maxDriftPx * 0.68f);
                if (surf.h[idx] > cap) {
                    excess += (surf.h[idx] - cap);
                    surf.h[idx] = cap;
                }
            }
            if (excess > 1.6f) {
                const int drops = (std::min)(4, 1 + static_cast<int>(excess * 0.45f));
                for (int d = 0; d < drops; ++d) {
                    const float vx = RandRangeF(10.0f, 34.0f) + s.currentWind * 0.2f;
                    const float vy = RandRangeF(12.0f, 42.0f);
                    const float cr = RandRangeF(1.8f, 3.4f);
                    SpawnClump(s, static_cast<float>(surf.x1 + 2), static_cast<float>(surf.y - 2), vx, vy, cr);
                }
            }
        }
    }

    int newMax = surf.maxH;
    for (int i = (std::max)(0, s0 - 1); i <= (std::min)(w - 1, s1 + 1); ++i) {
        const int hi = static_cast<int>(std::ceil(surf.h[i]));
        if (hi > newMax) newMax = hi;
    }
    surf.maxH = newMax;

    s.damage.Add({
        surf.x0 + (std::max)(0, s0 - 2) - 2,
        surf.y - surf.maxH - 3,
        surf.x0 + (std::min)(w, s1 + 3) + 2,
        surf.y + 2
    });
}

void RebuildSnowSurfaces(SnowState& s, const ScreenData* data, int frameW, int frameH, bool firstInit) {
    const int floorY = data->FloorY(frameH, true);
    std::vector<SnowSurface> next;

    for (const DesktopPlatform& dp : data->desktopPlatforms) {
        if (dp.owner == 0 && !dp.ledge) continue;
        const int x0 = (std::max)(0, dp.rect.left + 2);
        const int x1 = (std::min)(frameW, dp.rect.right - 2);
        if (x1 - x0 < 48 || dp.rect.top < 18 || dp.rect.top >= floorY - 14) continue;

        SnowSurface sf;
        sf.x0 = x0;
        sf.x1 = x1;
        sf.y = dp.rect.top;
        sf.isFloor = false;
        sf.owner = dp.owner;
        sf.ownerLeft = dp.ownerLeft;
        sf.h.assign(static_cast<size_t>(x1 - x0), 0.0f);
        next.push_back(std::move(sf));
    }

    // Floor / taskbar surface
    {
        SnowSurface fl;
        fl.x0 = 0;
        fl.x1 = frameW;
        fl.y = floorY;
        fl.isFloor = true;
        fl.h.assign(static_cast<size_t>(frameW), 0.0f);
        next.push_back(std::move(fl));
    }

    // Sort top-to-bottom so falling snow tests upper platforms first
    std::sort(next.begin(), next.end(), [](const SnowSurface& a, const SnowSurface& b) {
        return a.y < b.y;
    });

    if (!firstInit && !s.surfaces.empty()) {
        std::vector<bool> usedOld(s.surfaces.size(), false);
        for (SnowSurface& ns : next) {
            for (size_t oi = 0; oi < s.surfaces.size(); ++oi) {
                if (usedOld[oi]) continue;
                const SnowSurface& os = s.surfaces[oi];
                if (ns.isFloor && os.isFloor && std::abs(ns.y - os.y) <= 2) {
                    const int copyW = (std::min)(static_cast<int>(ns.h.size()), static_cast<int>(os.h.size()));
                    std::copy(os.h.begin(), os.h.begin() + copyW, ns.h.begin());
                    ns.maxH = os.maxH;
                    usedOld[oi] = true;
                    break;
                }
                if (!ns.isFloor && !os.isFloor && ns.owner != 0 && ns.owner == os.owner &&
                    std::abs(ns.y - os.y) <= 4 && std::abs(ns.ownerLeft - os.ownerLeft) <= 6) {
                    const int shift = ns.x0 - os.x0;
                    int maxH = 0;
                    for (int i = 0; i < ns.x1 - ns.x0; ++i) {
                        const int srcIdx = i + shift;
                        if (srcIdx >= 0 && srcIdx < os.x1 - os.x0) {
                            ns.h[i] = os.h[srcIdx];
                            const int hi = static_cast<int>(std::ceil(ns.h[i]));
                            if (hi > maxH) maxH = hi;
                        }
                    }
                    ns.maxH = maxH;
                    if (os.maxH > 0) {
                        s.damage.Add(os.Bounds());
                        s.damage.Add(ns.Bounds());
                    }
                    usedOld[oi] = true;
                    break;
                }
            }
        }

        // Any snowdrift on a window that moved away or closed crumbles into falling snow clumps
        for (size_t oi = 0; oi < s.surfaces.size(); ++oi) {
            if (usedOld[oi]) continue;
            const SnowSurface& os = s.surfaces[oi];
            if (os.maxH <= 0) continue;
            s.damage.Add(os.Bounds());
            const int w = os.x1 - os.x0;
            for (int i = 3; i < w - 3; i += 9) {
                if (os.h[i] > 1.8f) {
                    const float vx = RandRangeF(-22.0f, 22.0f) + s.currentWind * 0.25f;
                    const float vy = RandRangeF(8.0f, 38.0f);
                    const float cr = std::clamp(os.h[i] * 0.22f, 1.8f, 3.8f);
                    SpawnClump(s, static_cast<float>(os.x0 + i), static_cast<float>(os.y) - os.h[i] * 0.5f, vx, vy, cr);
                }
            }
        }
    }

    s.surfaces = std::move(next);
}

// Fast 16.16 fixed-point 4-tap bilinear rotated + 3D-foreshortened sprite blit
void DrawSnowflake(const Frame& frame, const Snowflake& f) {
    if (!f.active || f.spriteSize <= 1 || f.sprite.empty()) return;

    float alphaF = 1.0f;
    if (f.melting) {
        const float inv = 1.0f - f.meltProgress;
        alphaF = inv * inv;
    }
    const int alphaScale = static_cast<int>(std::lround(alphaF * 255.0f));
    if (alphaScale <= 0) return;

    const float tiltScale = 0.76f + 0.24f * std::sin(f.tiltPhase);
    const float scale = f.drawScale * (f.melting ? (1.0f - 0.25f * f.meltProgress) : 1.0f);
    if (scale <= 0.05f) return;

    const int boxR = static_cast<int>(std::ceil(static_cast<float>(f.spriteSize) * 0.52f * scale)) + 1;
    const int cx = static_cast<int>(std::lround(f.x));
    const int cy = static_cast<int>(std::lround(f.y));
    const int x0 = (std::max)(0, cx - boxR);
    const int x1 = (std::min)(frame.width - 1, cx + boxR);
    const int y0 = (std::max)(0, cy - boxR);
    const int y1 = (std::min)(frame.height - 1, cy + boxR);
    if (x0 > x1 || y0 > y1) return;

    const float cosA = std::cos(f.angle);
    const float sinA = std::sin(f.angle);
    const float invS1 = 1.0f / scale;
    const float invS2 = 1.0f / (scale * tiltScale);

    const float du_dx_f = cosA * invS1;
    const float du_dy_f = sinA * invS1;
    const float dv_dx_f = -sinA * invS2;
    const float dv_dy_f = cosA * invS2;

    const float halfS = static_cast<float>(f.spriteSize) * 0.5f - 0.5f;
    const float startDx = static_cast<float>(x0) - f.x;
    const float startDy = static_cast<float>(y0) - f.y;

    const int32_t du_dx = static_cast<int32_t>(std::lround(du_dx_f * 65536.0f));
    const int32_t du_dy = static_cast<int32_t>(std::lround(du_dy_f * 65536.0f));
    const int32_t dv_dx = static_cast<int32_t>(std::lround(dv_dx_f * 65536.0f));
    const int32_t dv_dy = static_cast<int32_t>(std::lround(dv_dy_f * 65536.0f));

    int32_t rowU = static_cast<int32_t>(std::lround((halfS + startDx * du_dx_f + startDy * du_dy_f) * 65536.0f));
    int32_t rowV = static_cast<int32_t>(std::lround((halfS + startDx * dv_dx_f + startDy * dv_dy_f) * 65536.0f));

    const int S = f.spriteSize;
    const uint32_t maxFixed = static_cast<uint32_t>(S - 1) << 16;
    const uint32_t* sp = f.sprite.data();

    for (int y = y0; y <= y1; ++y) {
        uint32_t* dstRow = frame.Row(y);
        int32_t u = rowU;
        int32_t v = rowV;
        for (int x = x0; x <= x1; ++x) {
            if (static_cast<uint32_t>(u) < maxFixed && static_cast<uint32_t>(v) < maxFixed) {
                const int iu = u >> 16;
                const int iv = v >> 16;
                const size_t idx = static_cast<size_t>(iv) * S + iu;
                const uint32_t p00 = sp[idx];
                const uint32_t p10 = sp[idx + 1];
                const uint32_t p01 = sp[idx + S];
                const uint32_t p11 = sp[idx + S + 1];
                if ((p00 | p10 | p01 | p11) != 0) {
                    const uint32_t fx = (static_cast<uint32_t>(u) >> 8) & 0xFFu;
                    const uint32_t fy = (static_cast<uint32_t>(v) >> 8) & 0xFFu;
                    const uint32_t ifx = 256u - fx;
                    const uint32_t ify = 256u - fy;
                    const uint32_t w00 = (ifx * ify) >> 8;
                    const uint32_t w10 = (fx * ify) >> 8;
                    const uint32_t w01 = (ifx * fy) >> 8;
                    const uint32_t w11 = (fx * fy) >> 8;

                    uint32_t a = (((p00 >> 24) & 0xFFu) * w00 + ((p10 >> 24) & 0xFFu) * w10 +
                                  ((p01 >> 24) & 0xFFu) * w01 + ((p11 >> 24) & 0xFFu) * w11) >> 8;
                    if (a > 0) {
                        uint32_t r = (((p00 >> 16) & 0xFFu) * w00 + ((p10 >> 16) & 0xFFu) * w10 +
                                      ((p01 >> 16) & 0xFFu) * w01 + ((p11 >> 16) & 0xFFu) * w11) >> 8;
                        uint32_t g = (((p00 >> 8) & 0xFFu) * w00 + ((p10 >> 8) & 0xFFu) * w10 +
                                      ((p01 >> 8) & 0xFFu) * w01 + ((p11 >> 8) & 0xFFu) * w11) >> 8;
                        uint32_t b = ((p00 & 0xFFu) * w00 + (p10 & 0xFFu) * w10 +
                                      (p01 & 0xFFu) * w01 + (p11 & 0xFFu) * w11) >> 8;
                        if (alphaScale < 255) {
                            a = (a * static_cast<uint32_t>(alphaScale)) / 255u;
                            r = (r * static_cast<uint32_t>(alphaScale)) / 255u;
                            g = (g * static_cast<uint32_t>(alphaScale)) / 255u;
                            b = (b * static_cast<uint32_t>(alphaScale)) / 255u;
                        }
                        if (a > 0) {
                            BlendPremul(dstRow[x], (a << 24) | (r << 16) | (g << 8) | b);
                        }
                    }
                }
            }
            u += du_dx;
            v += dv_dx;
        }
        rowU += du_dy;
        rowV += dv_dy;
    }
}

void DrawSnowSurfaceClipped(const Frame& frame, const SnowSurface& surf, const IRect& clip, const SnowPalette& pal) {
    if (surf.maxH <= 0) return;
    const IRect hit = IntersectRects(surf.Bounds(), clip);
    if (hit.Empty()) return;

    const int cx0 = (std::max)(hit.left, surf.x0);
    const int cx1 = (std::min)(hit.right, surf.x1);
    if (cx0 >= cx1) return;

    for (int x = cx0; x < cx1; ++x) {
        const float hf = surf.h[x - surf.x0];
        if (hf <= 0.12f) continue;

        const float topF = static_cast<float>(surf.y) - hf;
        const int topI = static_cast<int>(std::floor(topF));
        const float frac = 1.0f - (topF - static_cast<float>(topI));

        const int yStart = (std::max)(hit.top, topI - 1);
        const int yEnd = (std::min)(hit.bottom, surf.y);
        for (int y = yStart; y < yEnd; ++y) {
            if (y == topI - 1) {
                // Soft dark contrast rim just above the snow contour so white snow pops on white windows
                const uint8_t sa = static_cast<uint8_t>(std::lround(55.0f * frac));
                if (sa > 0) {
                    BlendPremul(frame.Row(y)[x], PremulARGB(sa, pal.shadow.r, pal.shadow.g, pal.shadow.b));
                }
                continue;
            }

            uint8_t a = 248;
            if (y == topI) {
                a = static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround(248.0f * frac)), 0, 248));
            }
            if (a == 0) continue;

            const int fromBase = surf.y - 1 - y;
            RgbColor col = pal.driftTop;
            if (fromBase < 4) {
                const int t = (4 - fromBase) * 52; // 0..208 blend toward shaded driftBase
                col.r = static_cast<uint8_t>((pal.driftTop.r * (256 - t) + pal.driftBase.r * t) >> 8);
                col.g = static_cast<uint8_t>((pal.driftTop.g * (256 - t) + pal.driftBase.g * t) >> 8);
                col.b = static_cast<uint8_t>((pal.driftTop.b * (256 - t) + pal.driftBase.b * t) >> 8);
            } else if (y == topI + 1 && ((x * 13 + surf.y * 7) & 31) == 0) {
                col = { 255, 255, 255 };
            }
            BlendPremul(frame.Row(y)[x], PremulARGB(a, col.r, col.g, col.b));
        }
    }
}

void DrawClump(const Frame& frame, const SnowClump& c, const SnowPalette& pal) {
    if (!c.active) return;
    const int r = static_cast<int>(std::ceil(c.radius)) + 1;
    const int ix = static_cast<int>(std::lround(c.x));
    const int iy = static_cast<int>(std::lround(c.y));
    const int x0 = (std::max)(0, ix - r);
    const int x1 = (std::min)(frame.width - 1, ix + r);
    const int y0 = (std::max)(0, iy - r);
    const int y1 = (std::min)(frame.height - 1, iy + r);

    for (int y = y0; y <= y1; ++y) {
        const float dy = static_cast<float>(y) - c.y;
        uint32_t* row = frame.Row(y);
        for (int x = x0; x <= x1; ++x) {
            const float dx = static_cast<float>(x) - c.x;
            const float d = std::sqrt(dx * dx + dy * dy);
            if (d <= c.radius + 0.8f) {
                if (d > c.radius - 0.1f) {
                    const float hc = std::clamp((c.radius + 0.8f - d) / 0.9f, 0.0f, 1.0f);
                    BlendPremul(row[x], PremulARGB(static_cast<uint8_t>(65.0f * hc), pal.shadow.r, pal.shadow.g, pal.shadow.b));
                }
                if (d <= c.radius + 0.3f) {
                    const float cov = std::clamp((c.radius + 0.3f - d) / 0.9f, 0.0f, 1.0f);
                    BlendPremul(row[x], PremulARGB(static_cast<uint8_t>(235.0f * cov), pal.driftTop.r, pal.driftTop.g, pal.driftTop.b));
                }
            }
        }
    }
}

} // namespace

void RenderSnow(const Frame& frame, ScreenData* data) {
    if (!data || frame.width <= 0 || frame.height <= 0) return;

    auto& s = data->GetCustomState<SnowState>(SNOW_ID);
    const uint64_t now = NowMs();

    if (s.lastW != frame.width || s.lastH != frame.height) {
        s.lastW = frame.width;
        s.lastH = frame.height;
        s.flakes.assign(MAX_FLAKES, Snowflake{});
        s.clumps.assign(MAX_CLUMPS, SnowClump{});
        s.surfaces.clear();
        s.lastTick = now;
        s.windTime = 0.0f;
        s.initialized = false;
        s.lastPlatformsVersion = data->desktopPlatformsVersion;
        s.lastStyle = g_SnowStyle;
        s.lastSizeSetting = g_SnowFlakeSize;
        RebuildSnowSurfaces(s, data, frame.width, frame.height, true);
    }

    const float dt = static_cast<float>((std::min)(now - s.lastTick, static_cast<uint64_t>(100))) / 1000.0f;
    s.lastTick = now;

    if (s.lastPlatformsVersion != data->desktopPlatformsVersion) {
        s.lastPlatformsVersion = data->desktopPlatformsVersion;
        RebuildSnowSurfaces(s, data, frame.width, frame.height, false);
    }

    const SnowPalette pal = MakeSnowPalette(g_SnowStyle);
    const bool rebakeAll = (s.lastStyle != g_SnowStyle) || (std::abs(s.lastSizeSetting - g_SnowFlakeSize) > 0.02f);
    if (rebakeAll) {
        s.lastStyle = g_SnowStyle;
        s.lastSizeSetting = g_SnowFlakeSize;
        const float resScale = std::clamp(static_cast<float>(frame.height) / 1080.0f, 0.45f, 2.2f);
        for (Snowflake& f : s.flakes) {
            if (!f.active) continue;
            const float baseR = (f.depth >= 0.5f) ? RandRangeF(16.0f, 32.0f) : RandRangeF(5.5f, 10.0f);
            f.radius = std::clamp(baseR * resScale * g_SnowFlakeSize, 4.5f, 74.0f);
            BakeUniqueCrystal(f, s, pal, g_SnowStyle == SNOW_STYLE_AURORA);
        }
    }

    const int targetCount = std::clamp(g_SnowCount, 12, MAX_FLAKES);
    const float resScale = std::clamp(static_cast<float>(frame.height) / 1080.0f, 0.45f, 2.2f);
    const float maxDriftPx = std::clamp(static_cast<float>(g_SnowMaxDrift) * resScale, 6.0f, 64.0f);

    if (!s.initialized) {
        s.initialized = true;
        for (int i = 0; i < targetCount; ++i) {
            SpawnSnowflake(s.flakes[i], s, pal, frame.width, frame.height, true);
        }
        // Subtle initial dusting in preview mode so preview immediately shows snowdrifts
        if (data->isPreview && g_SnowAccumulate) {
            for (SnowSurface& sf : s.surfaces) {
                for (int k = 0; k < 5; ++k) {
                    const float rx = static_cast<float>(RandRange(sf.x0 + 8, (std::max)(sf.x0 + 9, sf.x1 - 8)));
                    DepositSnowOnSurface(s, sf, rx, 2.2f, 16.0f, maxDriftPx);
                }
            }
        }
    }

    // Sync active flake count with SnowCount slider
    for (int i = 0; i < MAX_FLAKES; ++i) {
        if (i < targetCount && !s.flakes[i].active) {
            SpawnSnowflake(s.flakes[i], s, pal, frame.width, frame.height, false);
        } else if (i >= targetCount && s.flakes[i].active) {
            const int br = FlakeScreenBoxRadius(s.flakes[i]);
            const int ix = static_cast<int>(std::lround(s.flakes[i].x));
            const int iy = static_cast<int>(std::lround(s.flakes[i].y));
            s.damage.Add({ ix - br, iy - br, ix + br + 1, iy + br + 1 });
            s.flakes[i].active = false;
        }
    }

    // Smooth layered wind & gusts
    const float spd = std::clamp(g_SnowSpeed, 0.25f, 3.0f);
    s.windTime += dt * (0.45f + 0.25f * spd);
    const float gustWave = 0.55f * std::sin(s.windTime * 0.65f) +
                           0.30f * std::sin(s.windTime * 1.45f + 1.3f) +
                           0.15f * std::cos(s.windTime * 2.6f);
    s.currentWind = (28.0f + 56.0f * gustWave) * g_SnowWind * resScale;

    // Gentle drift melt when Pile on Windows is turned off
    if (!g_SnowAccumulate) {
        for (SnowSurface& sf : s.surfaces) {
            if (sf.maxH <= 0) continue;
            s.damage.Add(sf.Bounds());
            int newMax = 0;
            for (float& hv : sf.h) {
                hv = (std::max)(0.0f, hv - dt * 14.0f);
                const int hi = static_cast<int>(std::ceil(hv));
                if (hi > newMax) newMax = hi;
            }
            sf.maxH = newMax;
        }
    }

    const int floorY = data->FloorY(frame.height, true);

    // Update snowflakes
    for (Snowflake& f : s.flakes) {
        if (!f.active) continue;

        if (f.melting) {
            f.meltProgress += dt * 2.8f;
            const int br = FlakeScreenBoxRadius(f);
            const int ix = static_cast<int>(std::lround(f.x));
            const int iy = static_cast<int>(std::lround(f.y));
            s.damage.Add({ ix - br, iy - br, ix + br + 1, iy + br + 1 });
            if (f.meltProgress >= 1.0f) {
                SpawnSnowflake(f, s, pal, frame.width, frame.height, false);
            }
            continue;
        }

        const float prevY = f.y;
        f.swayPhase += dt * f.swayFreq * (0.7f + 0.3f * spd);
        f.tiltPhase += dt * f.tiltSpeed * (0.7f + 0.3f * spd);
        f.angle = std::fmod(f.angle + f.spinVel * dt * (0.65f + 0.35f * spd), TWO_PI_F);
        if (f.angle < 0.0f) f.angle += TWO_PI_F;

        const float flutterVx = std::cos(f.swayPhase) * f.swayAmp;
        f.vx = s.currentWind * (0.45f + 0.55f * f.depth) + flutterVx;
        f.x += f.vx * dt;
        f.y += f.vy * spd * dt;

        // Horizontal wraparound so wind never empties one side of the screen
        const float wrapPad = f.radius + 32.0f;
        if (f.x < -wrapPad) {
            f.x += static_cast<float>(frame.width) + wrapPad * 2.0f;
        } else if (f.x > static_cast<float>(frame.width) + wrapPad) {
            f.x -= static_cast<float>(frame.width) + wrapPad * 2.0f;
        }

        // Collision with desktopPlatforms & taskbar
        if (g_SnowAccumulate) {
            const int ix = static_cast<int>(std::lround(f.x));
            const float contactOffset = f.radius * 0.32f;
            const float prevBot = prevY + contactOffset;
            const float curBot = f.y + contactOffset;

            for (SnowSurface& sf : s.surfaces) {
                if (ix < sf.x0 || ix >= sf.x1) continue;
                // Far-background flakes sometimes drift behind upper windows to reach lower ones
                if (!sf.isFloor && f.depth < 0.45f && ((ix + sf.y) & 1) == 0) continue;

                const float surfTop = static_cast<float>(sf.y) - sf.h[ix - sf.x0];
                if (prevBot <= surfTop + 4.0f && curBot >= surfTop) {
                    const float addH = std::clamp(f.radius * 0.12f, 0.7f, 3.2f);
                    const float spread = std::clamp(f.radius * 0.85f, 5.0f, 26.0f);
                    DepositSnowOnSurface(s, sf, f.x, addH, spread, maxDriftPx);
                    f.y = surfTop - contactOffset * 0.35f;
                    f.melting = true;
                    f.meltProgress = 0.0f;
                    break;
                }
            }
        }

        if (!f.melting && f.y - f.radius > static_cast<float>(std::max(frame.height, floorY)) + 16.0f) {
            SpawnSnowflake(f, s, pal, frame.width, frame.height, false);
        }

        const int br = FlakeScreenBoxRadius(f);
        const int ix = static_cast<int>(std::lround(f.x));
        const int iy = static_cast<int>(std::lround(f.y));
        s.damage.Add({ ix - br, iy - br, ix + br + 1, iy + br + 1 });
    }

    // Update corner-spill & crumbled snow clumps
    for (SnowClump& c : s.clumps) {
        if (!c.active) continue;
        const float prevY = c.y;
        c.life += dt;
        c.vy += 260.0f * resScale * dt;
        c.vx += (s.currentWind * 0.3f - c.vx * 0.8f) * dt;
        c.x += c.vx * dt;
        c.y += c.vy * dt;

        const int r = static_cast<int>(std::ceil(c.radius)) + 2;
        const int ix = static_cast<int>(std::lround(c.x));
        const int iy = static_cast<int>(std::lround(c.y));
        s.damage.Add({ ix - r, iy - r, ix + r + 1, iy + r + 1 });

        if (g_SnowAccumulate && c.life > 0.08f) {
            for (SnowSurface& sf : s.surfaces) {
                if (ix < sf.x0 || ix >= sf.x1) continue;
                const float surfTop = static_cast<float>(sf.y) - sf.h[ix - sf.x0];
                if (prevY <= surfTop + 3.0f && c.y >= surfTop) {
                    DepositSnowOnSurface(s, sf, c.x, c.radius * 0.45f, c.radius * 3.0f, maxDriftPx);
                    c.active = false;
                    break;
                }
            }
        }
        if (c.active && (c.y > static_cast<float>(frame.height + 16) || c.x < -30.0f || c.x > static_cast<float>(frame.width + 30))) {
            c.active = false;
        }
    }

    s.damage.Begin(frame, *data);

    // 1. Background parallax snowflakes
    for (const Snowflake& f : s.flakes) {
        if (f.active && f.depth < 0.50f) DrawSnowflake(frame, f);
    }

    // 2. Accumulated snowdrifts on windows & taskbar (clipped strictly to dirty regions)
    if (data->dirtyAll) {
        const IRect full = frame.Bounds();
        for (const SnowSurface& sf : s.surfaces) {
            DrawSnowSurfaceClipped(frame, sf, full, pal);
        }
    } else {
        for (const IRect& r : data->dirtyRects) {
            for (const SnowSurface& sf : s.surfaces) {
                DrawSnowSurfaceClipped(frame, sf, r, pal);
            }
        }
    }

    // 3. Falling corner-spill snow clumps
    for (const SnowClump& c : s.clumps) {
        if (c.active) DrawClump(frame, c, pal);
    }

    // 4. Big foreground unique showcase crystals
    for (const Snowflake& f : s.flakes) {
        if (f.active && f.depth >= 0.50f) DrawSnowflake(frame, f);
    }
}

REGISTER_SCREENSAVER(
    SNOW_ID,
    L"Snowfall & Drift",
    "snow",
    { "snowfall", "snowflakes", "winter" },
    WRAP_FRAME(RenderSnow),
    GetSnowSettings(),
    true,
    true
);
