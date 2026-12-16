#include "ScreensaverRegistry.h"
#include "ScreenData.h"
#include "PixelCanvas.h"
#include "ColorTheme.h"
#include "../settings/SandSettings.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>
#include "Random.h"

namespace {

constexpr int SAND_ID = 39;

enum Cell : uint8_t { EMPTY = 0, STONE, SAND, WATER, FIRE };

struct Emitter {
    float x;      // grid column
    float phase;  // drift phase
    float drift;  // drift speed
    Cell material;
};

struct SandState {
    int gw = 0, gh = 0, grain = 0;
    std::vector<uint8_t> type;
    std::vector<uint8_t> life;    // fire lifetime
    std::vector<uint32_t> color;
    std::vector<uint8_t> moved;   // frame stamp, so a cell moves once per frame
    uint8_t stamp = 1;
    std::vector<Emitter> emitters;
    int filled = 0;
    int capacity = 1;
    int frame = 0;
    int theme = -1;
    PixelCanvas canvas;
};

static uint32_t Jitter(uint32_t rgb, int amount) {
    const int j = (Rand() % (amount * 2 + 1)) - amount;
    auto ch = [&](int sh) { return static_cast<uint32_t>(std::clamp(static_cast<int>((rgb >> sh) & 0xFF) + j, 0, 255)) << sh; };
    return ch(16) | ch(8) | ch(0);
}

static uint32_t SandColor(const SandState& s) {
    if (g_SandTheme != COLOR_THEME_DEFAULT) {
        return Jitter(ScaleColorTheme(g_SandTheme, static_cast<uint8_t>(170 + (s.frame / 90) % 4 * 25), 0xFFFFFF), 18);
    }
    // Slowly cycling sand tones lay down visible strata.
    static constexpr uint32_t TONES[] = { 0xE6BE6E, 0xC8784A, 0xF0DCA0, 0xD2A064, 0xB4644A };
    return Jitter(TONES[(s.frame / 120) % 5], 16);
}

static uint32_t WaterColor() {
    if (g_SandTheme != COLOR_THEME_DEFAULT) return Jitter(ScaleColorTheme(g_SandTheme, 120, 0xFFFFFF), 10);
    return Jitter(0x3C78DC, 12);
}

static uint32_t FireColor(int lifeLeft) {
    if (lifeLeft > 20) return 0xFFF0B4;
    if (lifeLeft > 12) return 0xFFB43C;
    if (lifeLeft > 6) return 0xE6501E;
    return 0x8C2814;
}

static std::vector<Cell> EnabledMaterials() {
    std::vector<Cell> m;
    if (g_SandUseSand) m.push_back(SAND);
    if (g_SandUseWater) m.push_back(WATER);
    if (m.empty()) m.push_back(SAND);
    return m;
}

static void Reset(SandState& s) {
    const size_t n = static_cast<size_t>(s.gw) * s.gh;
    s.type.assign(n, EMPTY);
    s.life.assign(n, 0);
    s.color.assign(n, 0);
    s.moved.assign(n, 0);
    s.filled = 0;
    s.frame = 0;
    s.theme = g_SandTheme;

    // Floor plus random stone ledges in the middle band of the screen.
    for (int x = 0; x < s.gw; ++x) {
        s.type[static_cast<size_t>(s.gh - 1) * s.gw + x] = STONE;
        s.color[static_cast<size_t>(s.gh - 1) * s.gw + x] = 0x5A5F6E;
    }
    const int ledges = std::clamp(g_SandLedges, 0, 8);
    for (int i = 0; i < ledges; ++i) {
        const int len = s.gw / 8 + Rand() % (s.gw / 6 + 1);
        const int x0 = Rand() % (std::max)(1, s.gw - len);
        const int y = s.gh / 4 + Rand() % (std::max)(1, s.gh / 2);
        const int tilt = (Rand() % 3) - 1;
        for (int k = 0; k < len; ++k) {
            const int yy = std::clamp(y + (tilt * k) / 6, 1, s.gh - 2);
            const size_t idx = static_cast<size_t>(yy) * s.gw + x0 + k;
            s.type[idx] = STONE;
            s.color[idx] = Jitter(0x5A5F6E, 8);
        }
    }

    const std::vector<Cell> mats = EnabledMaterials();
    const int count = std::clamp(g_SandEmitters, 1, 6);
    s.emitters.clear();
    for (int i = 0; i < count; ++i) {
        Emitter e;
        e.x = (i + 0.5f) * s.gw / count;
        e.phase = (Rand() % 628) * 0.01f;
        e.drift = 0.004f + (Rand() % 100) * 0.00008f;
        e.material = mats[i % mats.size()];
        s.emitters.push_back(e);
    }
    int stone = 0;
    for (uint8_t t : s.type) stone += (t == STONE);
    s.capacity = (std::max)(1, static_cast<int>(n) - stone);
}

static inline bool Free(const SandState& s, int x, int y, bool sandMove) {
    if (x < 0 || x >= s.gw || y < 0 || y >= s.gh) return false;
    const uint8_t t = s.type[static_cast<size_t>(y) * s.gw + x];
    return t == EMPTY || (sandMove && t == WATER);
}

static inline void Swap(SandState& s, size_t a, size_t b) {
    std::swap(s.type[a], s.type[b]);
    std::swap(s.life[a], s.life[b]);
    std::swap(s.color[a], s.color[b]);
    s.moved[a] = s.stamp;
    s.moved[b] = s.stamp;
}

static void Spawn(SandState& s, int x, int y, Cell material) {
    if (x < 0 || x >= s.gw || y < 0 || y >= s.gh) return;
    const size_t idx = static_cast<size_t>(y) * s.gw + x;
    if (s.type[idx] != EMPTY) return;
    s.type[idx] = material;
    if (material == FIRE) {
        s.life[idx] = static_cast<uint8_t>(18 + Rand() % 14);
        s.color[idx] = FireColor(s.life[idx]);
        return;
    }
    s.color[idx] = material == SAND ? SandColor(s) : WaterColor();
    ++s.filled;
}

static void Step(SandState& s) {
    s.stamp = static_cast<uint8_t>(s.stamp == 255 ? 1 : s.stamp + 1);
    const int gw = s.gw;

    // Falling material: scan bottom-up so a grain moves at most once.
    for (int y = s.gh - 2; y >= 0; --y) {
        const bool leftFirst = ((y + s.frame) & 1) != 0;
        for (int i = 0; i < gw; ++i) {
            const int x = leftFirst ? i : gw - 1 - i;
            const size_t idx = static_cast<size_t>(y) * gw + x;
            const uint8_t t = s.type[idx];
            if ((t != SAND && t != WATER) || s.moved[idx] == s.stamp) continue;
            const bool isSand = t == SAND;
            const int dir = (Rand() & 1) ? 1 : -1;

            if (Free(s, x, y + 1, isSand)) {
                // Free fall covers several cells per frame.
                int fall = 1;
                while (fall < 4 && Free(s, x, y + fall + 1, isSand)) ++fall;
                Swap(s, idx, idx + static_cast<size_t>(gw) * fall);
                continue;
            }
            if (Free(s, x + dir, y + 1, isSand)) { Swap(s, idx, idx + gw + dir); continue; }
            if (Free(s, x - dir, y + 1, isSand)) { Swap(s, idx, idx + gw - dir); continue; }
            if (!isSand) {
                if (Free(s, x + dir, y, false)) { Swap(s, idx, idx + dir); continue; }
                if (Free(s, x - dir, y, false)) { Swap(s, idx, idx - dir); continue; }
            }
        }
    }

    // Fire rises and burns out; water puts it out.
    for (int y = 1; y < s.gh; ++y) {
        for (int x = 0; x < gw; ++x) {
            const size_t idx = static_cast<size_t>(y) * gw + x;
            if (s.type[idx] != FIRE || s.moved[idx] == s.stamp) continue;
            const bool wet = (x > 0 && s.type[idx - 1] == WATER) || (x + 1 < gw && s.type[idx + 1] == WATER) || s.type[idx - gw] == WATER;
            if (wet || s.life[idx] <= 1) {
                s.type[idx] = EMPTY;
                continue;
            }
            --s.life[idx];
            s.color[idx] = FireColor(s.life[idx]);
            const int nx = x + (Rand() % 3) - 1;
            if (nx >= 0 && nx < gw && s.type[static_cast<size_t>(y - 1) * gw + nx] == EMPTY) {
                Swap(s, idx, static_cast<size_t>(y - 1) * gw + nx);
            }
        }
    }
}

// A burst of flames on top of a random pile.
static void Ignite(SandState& s) {
    const int x = 2 + Rand() % (std::max)(1, s.gw - 4);
    for (int y = 1; y < s.gh; ++y) {
        if (s.type[static_cast<size_t>(y) * s.gw + x] == SAND) {
            for (int k = 0; k < 6; ++k) Spawn(s, x + (Rand() % 5) - 2, y - 1 - Rand() % 2, FIRE);
            return;
        }
    }
}

} // namespace

void RenderSand(const Frame& frame, ScreenData* data) {
    const int width = frame.width;
    const int height = frame.height;
    if (width <= 0 || height <= 0) return;
    auto& s = data->GetCustomState<SandState>(SAND_ID);

    const int grain = data->isPreview ? 2 : std::clamp(g_SandGrain, 2, 8);
    const int gw = (std::max)(8, width / grain);
    const int gh = (std::max)(8, height / grain);
    if (gw != s.gw || gh != s.gh || grain != s.grain || s.theme != g_SandTheme) {
        s.gw = gw;
        s.gh = gh;
        s.grain = grain;
        Reset(s);
    }

    // Emitters drift along the top and pour their material.
    const int rate = std::clamp(g_SandRate, 1, 20);
    for (Emitter& e : s.emitters) {
        e.phase += e.drift * 6.2831853f;
        const float x = e.x + sinf(e.phase) * s.gw * 0.08f;
        for (int k = 0; k < rate; ++k) {
            Spawn(s, static_cast<int>(x) + (Rand() % 5) - 2, Rand() % 3, e.material);
        }
    }
    if (g_SandUseFire && Rand() % 12 == 0) Ignite(s);

    Step(s);
    ++s.frame;

    if (s.filled * 100 >= s.capacity * std::clamp(g_SandResetFill, 50, 100)) Reset(s);

    // Paint each cell as a grain x grain block; one row of cells at a time.
    s.canvas.Begin(frame, 0, 0, width, height);
    for (int y = 0; y < s.gh; ++y) {
        const int py = y * grain;
        if (py >= height) break;
        uint32_t* row = s.canvas.Row(py);
        const uint8_t* t = s.type.data() + static_cast<size_t>(y) * s.gw;
        const uint32_t* c = s.color.data() + static_cast<size_t>(y) * s.gw;
        for (int x = 0; x < s.gw; ++x) {
            if (t[x] == EMPTY) continue;
            const uint32_t col = 0xFF000000u | c[x];
            const int px = x * grain;
            const int n = (std::min)(grain, width - px);
            for (int k = 0; k < n; ++k) row[px + k] = col;
        }
        const int rows = (std::min)(grain, height - py);
        for (int k = 1; k < rows; ++k) {
            std::copy(row, row + width, s.canvas.Row(py + k));
        }
    }
}

REGISTER_SCREENSAVER(
    SAND_ID,
    L"Falling Sand",
    "sand",
    { "sand", "falling-sand" },
    WRAP_FRAME(RenderSand),
    GetSandSettings(),
    false,
    false,
    &g_SandTransparent,
    OverlayKey::Solid
);
