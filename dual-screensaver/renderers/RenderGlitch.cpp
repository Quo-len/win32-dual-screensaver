#include "ScreensaverRegistry.h"
#include "ScreenData.h"
#include "PixelCanvas.h"
#include "Clock.h"
#include "Random.h"
#include "settings/GlitchSettings.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace {

constexpr int GLITCH_ID = 44;
constexpr int MAX_ARTIFACTS = 48;

enum class ArtifactKind : uint8_t {
    TearBand = 0,   // Horizontal signal tear / RGB scanline strip
    Macroblock,     // Corrupted GPU VRAM block cluster
    DeadLine,       // Thin horizontal or vertical ribbon-cable hairline
    StaticStrip,    // Semi-transparent TV/DP static noise band
    HotPixels,      // Stuck/hot subpixel cluster
};

struct GlitchArtifact {
    bool active = false;
    ArtifactKind kind = ArtifactKind::TearBand;
    int x = 0;
    int y = 0;
    int w = 0;
    int h = 0;
    int vx = 0;
    uint32_t seed = 0;
    uint8_t baseAlpha = 200;
    uint8_t colorIdx = 0;
    float age = 0.0f;
    float life = 0.2f;
};

struct GlitchState {
    std::vector<GlitchArtifact> pool;
    uint64_t lastTick = 0;
    float burstTimer = 0.0f;
    float burstRemaining = 0.0f;
    bool hadArtifacts = false;
};

inline uint32_t PremulARGB(uint8_t a, uint8_t r, uint8_t g, uint8_t b) {
    const uint32_t pa = a;
    const uint32_t pr = (static_cast<uint32_t>(r) * pa + 127) / 255;
    const uint32_t pg = (static_cast<uint32_t>(g) * pa + 127) / 255;
    const uint32_t pb = (static_cast<uint32_t>(b) * pa + 127) / 255;
    return (pa << 24) | (pr << 16) | (pg << 8) | pb;
}

inline uint32_t FastHash(uint32_t x) {
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    x ^= x >> 16;
    return x;
}

void PickRgbPalette(uint8_t idx, bool colorShift, uint8_t& r, uint8_t& g, uint8_t& b) {
    if (!colorShift) {
        static constexpr uint8_t kMono[] = { 235, 190, 140, 255, 100, 210 };
        const uint8_t v = kMono[idx % 6];
        r = v;
        g = v;
        b = v;
        return;
    }
    static constexpr uint8_t kPal[][3] = {
        { 0, 245, 255 },   // cyan
        { 255, 35, 165 },  // magenta
        { 255, 60, 45 },   // red
        { 50, 255, 110 },  // green
        { 80, 120, 255 },  // blue
        { 245, 248, 255 }, // white
    };
    const uint8_t* c = kPal[idx % 6];
    r = c[0];
    g = c[1];
    b = c[2];
}

void SpawnArtifact(GlitchArtifact& a, int w, int h, bool inBurst) {
    const int kindRoll = Rand() % 100;
    const uint32_t seed = static_cast<uint32_t>(Rand()) | (static_cast<uint32_t>(Rand()) << 16);
    const uint8_t colorIdx = static_cast<uint8_t>(Rand() % 6);

    a.active = true;
    a.age = 0.0f;
    a.seed = seed;
    a.colorIdx = colorIdx;
    a.vx = 0;

    if (kindRoll < 34) {
        a.kind = ArtifactKind::TearBand;
        const int minW = (std::max)(24, w / 8);
        const int spanW = (std::max)(1, w - minW);
        const int rw = minW + (Rand() % spanW);
        const int rh = (std::max)(2, (h / 180) + (Rand() % (std::max)(2, h / 45)));
        const int rx = (Rand() % w) - rw / 4;
        const int ry = Rand() % h;
        const int rvx = ((Rand() % 2) == 0 ? 1 : -1) * (std::max)(2, w / 240);
        const float rlife = 0.06f + static_cast<float>(Rand() % 16) * 0.01f;
        a.x = rx;
        a.y = ry;
        a.w = rw;
        a.h = rh;
        a.vx = rvx;
        a.baseAlpha = static_cast<uint8_t>(160 + (Rand() % 85));
        a.life = rlife;
    } else if (kindRoll < 62) {
        a.kind = ArtifactKind::Macroblock;
        const int cell = (std::max)(8, h / 64);
        const int bw = cell * (2 + (Rand() % 8));
        const int bh = cell * (1 + (Rand() % 5));
        const int rx = Rand() % (std::max)(1, w - bw / 2);
        const int ry = Rand() % (std::max)(1, h - bh / 2);
        const float rlife = (inBurst ? 0.08f : 0.14f) + static_cast<float>(Rand() % 22) * 0.01f;
        a.x = rx;
        a.y = ry;
        a.w = bw;
        a.h = bh;
        a.baseAlpha = static_cast<uint8_t>(175 + (Rand() % 75));
        a.life = rlife;
    } else if (kindRoll < 78) {
        a.kind = ArtifactKind::DeadLine;
        const bool horiz = (Rand() % 10) < 7;
        const int rx = Rand() % w;
        const int ry = Rand() % h;
        if (horiz) {
            const int len = (std::max)(40, w / 3 + (Rand() % (std::max)(1, w * 2 / 3)));
            a.x = rx - len / 3;
            a.y = ry;
            a.w = len;
            a.h = 1 + (Rand() % 2);
        } else {
            const int len = (std::max)(40, h / 3 + (Rand() % (std::max)(1, h * 2 / 3)));
            a.x = rx;
            a.y = ry - len / 3;
            a.w = 1 + (Rand() % 2);
            a.h = len;
        }
        a.baseAlpha = static_cast<uint8_t>(200 + (Rand() % 55));
        a.life = 0.08f + static_cast<float>(Rand() % 28) * 0.01f;
    } else if (kindRoll < 92) {
        a.kind = ArtifactKind::StaticStrip;
        const int rw = (std::max)(48, w / 4 + (Rand() % (std::max)(1, w * 3 / 4)));
        const int rh = (std::max)(4, h / 90 + (Rand() % (std::max)(2, h / 28)));
        const int rx = Rand() % (std::max)(1, w - rw / 2);
        const int ry = Rand() % (std::max)(1, h - rh);
        a.x = rx;
        a.y = ry;
        a.w = rw;
        a.h = rh;
        a.baseAlpha = static_cast<uint8_t>(120 + (Rand() % 95));
        a.life = 0.06f + static_cast<float>(Rand() % 14) * 0.01f;
    } else {
        a.kind = ArtifactKind::HotPixels;
        const int rw = (std::max)(12, w / 40);
        const int rh = (std::max)(12, h / 25);
        const int rx = Rand() % (std::max)(1, w - rw);
        const int ry = Rand() % (std::max)(1, h - rh);
        a.x = rx;
        a.y = ry;
        a.w = rw;
        a.h = rh;
        a.baseAlpha = 240;
        a.life = 0.25f + static_cast<float>(Rand() % 45) * 0.01f;
    }
}

void DrawArtifact(const Frame& frame, const GlitchArtifact& a, bool colorShift, uint64_t frameIdx) {
    const int x0 = (std::max)(0, a.x);
    const int y0 = (std::max)(0, a.y);
    const int x1 = (std::min)(frame.width, a.x + a.w);
    const int y1 = (std::min)(frame.height, a.y + a.h);
    if (x0 >= x1 || y0 >= y1) return;

    // Fade out sharply at the very end of the artifact's life.
    const float rem = (a.life - a.age) / (std::max)(0.001f, a.life);
    const float env = rem < 0.25f ? (rem / 0.25f) : 1.0f;
    const uint8_t alpha = static_cast<uint8_t>(std::clamp(a.baseAlpha * env, 0.0f, 255.0f));
    if (alpha == 0) return;

    const uint32_t tickSeed = a.seed ^ static_cast<uint32_t>(frameIdx * 0x9e3779b9u);

    switch (a.kind) {
    case ArtifactKind::TearBand: {
        uint8_t r = 0, g = 0, b = 0;
        PickRgbPalette(a.colorIdx, colorShift, r, g, b);
        const uint32_t mainCol = PremulARGB(alpha, r, g, b);
        const uint32_t altCol = colorShift
            ? PremulARGB(static_cast<uint8_t>(alpha * 3 / 4), b, r, g)
            : PremulARGB(static_cast<uint8_t>(alpha / 2), 180, 180, 180);
        for (int y = y0; y < y1; ++y) {
            const uint32_t rowHash = FastHash(tickSeed ^ static_cast<uint32_t>(y * 131));
            const int shift = static_cast<int>(rowHash % 17) - 8;
            const int rx0 = (std::max)(0, x0 + shift);
            const int rx1 = (std::min)(frame.width, x1 + shift);
            uint32_t* row = frame.Row(y);
            const uint32_t col = (rowHash & 3u) == 0 ? altCol : mainCol;
            for (int x = rx0; x < rx1; ++x) {
                if ((FastHash(static_cast<uint32_t>(x) ^ rowHash) & 7u) != 0) {
                    row[x] = col;
                }
            }
        }
        break;
    }
    case ArtifactKind::Macroblock: {
        const int sub = (std::max)(4, (y1 - y0) / 3);
        for (int y = y0; y < y1; ++y) {
            uint32_t* row = frame.Row(y);
            const int cy = (y - y0) / sub;
            for (int x = x0; x < x1; ++x) {
                const int cx = (x - x0) / sub;
                const uint32_t h = FastHash(a.seed ^ static_cast<uint32_t>(cx * 73 + cy * 313));
                if ((h & 3u) == 0) continue;
                uint8_t r = 0, g = 0, b = 0;
                PickRgbPalette(static_cast<uint8_t>(h >> 4), colorShift, r, g, b);
                // Subtle scanline modulation inside corrupted VRAM blocks
                if ((y & 1) == 0) {
                    row[x] = PremulARGB(alpha, r, g, b);
                } else {
                    row[x] = PremulARGB(static_cast<uint8_t>(alpha / 2), r / 2, g / 2, b / 2);
                }
            }
        }
        break;
    }
    case ArtifactKind::DeadLine: {
        uint8_t r = 0, g = 0, b = 0;
        PickRgbPalette(a.colorIdx, colorShift, r, g, b);
        const uint32_t col = PremulARGB(alpha, r, g, b);
        for (int y = y0; y < y1; ++y) {
            uint32_t* row = frame.Row(y);
            for (int x = x0; x < x1; ++x) {
                row[x] = col;
            }
        }
        break;
    }
    case ArtifactKind::StaticStrip: {
        for (int y = y0; y < y1; ++y) {
            uint32_t* row = frame.Row(y);
            uint32_t rowH = FastHash(tickSeed ^ static_cast<uint32_t>(y * 977));
            for (int x = x0; x < x1; ++x) {
                rowH = FastHash(rowH ^ static_cast<uint32_t>(x));
                if ((rowH & 1u) == 0) continue;
                const uint8_t luma = static_cast<uint8_t>(110 + ((rowH >> 8) & 127));
                if (colorShift && (rowH & 12u) == 0) {
                    uint8_t r = 0, g = 0, b = 0;
                    PickRgbPalette(static_cast<uint8_t>(rowH >> 16), true, r, g, b);
                    row[x] = PremulARGB(alpha, r, g, b);
                } else {
                    row[x] = PremulARGB(alpha, luma, luma, luma);
                }
            }
        }
        break;
    }
    case ArtifactKind::HotPixels: {
        const int count = 18;
        for (int i = 0; i < count; ++i) {
            const uint32_t h = FastHash(a.seed + static_cast<uint32_t>(i * 199));
            const int px = x0 + static_cast<int>(h % static_cast<uint32_t>(x1 - x0));
            const int py = y0 + static_cast<int>((h >> 12) % static_cast<uint32_t>(y1 - y0));
            uint8_t r = 0, g = 0, b = 0;
            PickRgbPalette(static_cast<uint8_t>(h >> 24), colorShift, r, g, b);
            const uint32_t col = PremulARGB(alpha, r, g, b);
            frame.Row(py)[px] = col;
            if (px + 1 < x1 && (h & 1u)) {
                frame.Row(py)[px + 1] = col;
            }
        }
        break;
    }
    }
}

} // namespace

void RenderGlitch(const Frame& frame, ScreenData* data) {
    if (frame.width <= 0 || frame.height <= 0 || !data) return;

    auto& s = data->GetCustomState<GlitchState>(GLITCH_ID);
    const uint64_t now = NowMs();
    if (s.pool.empty()) {
        s.pool.resize(MAX_ARTIFACTS);
        s.lastTick = now;
        s.burstTimer = 0.25f;
    }

    const float dt = static_cast<float>((std::min<uint64_t>)(now - s.lastTick, 200)) / 1000.0f;
    s.lastTick = now;

    const double intensity = std::clamp(static_cast<double>(g_GlitchIntensity), 0.3, 3.0);

    // Occasional signal-loss bursts interspersed with sparse ambient glitches.
    s.burstTimer -= dt;
    if (s.burstRemaining > 0.0f) {
        s.burstRemaining -= dt;
    } else if (s.burstTimer <= 0.0f) {
        const int burstRoll = Rand() % 100;
        if (burstRoll < 35) {
            s.burstRemaining = 0.15f + static_cast<float>(Rand() % 25) * 0.01f;
        }
        const float nextWait = static_cast<float>(1.2 + (Rand() % 30) * 0.1) / static_cast<float>(intensity);
        s.burstTimer = (std::max)(0.4f, nextWait);
    }

    const bool inBurst = s.burstRemaining > 0.0f;
    const int spawnChance = inBurst
        ? static_cast<int>(std::clamp(45.0 * intensity, 10.0, 95.0))
        : static_cast<int>(std::clamp(9.0 * intensity, 2.0, 40.0));
    const int maxSpawns = inBurst ? 4 : 1;

    int spawned = 0;
    bool hasActive = false;

    for (auto& a : s.pool) {
        if (a.active) {
            a.age += dt;
            a.x += a.vx;
            if (a.age >= a.life) {
                a.active = false;
            }
        }
        if (!a.active && spawned < maxSpawns) {
            if ((Rand() % 100) < spawnChance) {
                SpawnArtifact(a, frame.width, frame.height, inBurst);
                ++spawned;
            }
        }
        if (a.active) {
            hasActive = true;
            DrawArtifact(frame, a, g_GlitchColorShift, data->frameCounter);
        }
    }

    if (hasActive || s.hadArtifacts) {
        data->dirtyAll = true;
    }
    s.hadArtifacts = hasActive;
}

REGISTER_SCREENSAVER(
    GLITCH_ID,
    L"Monitor Glitch",
    "glitch",
    { "glitch", "artifacts", "crt" },
    WRAP_FRAME(RenderGlitch),
    GetGlitchSettings(),
    false,
    true
);
