#include "framework.h"
#include "ScreensaverRegistry.h"
#include "ScreenData.h"
#include "PixelCanvas.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <random>

namespace {

constexpr float CLIFFORD_PI = 3.14159265358979323846f;
constexpr int ORBITS = 4;

struct AttractorPreset {
    float a, b, c, d;
    float phaseR, phaseG, phaseB;
    float baseR, baseG, baseB;
    float ampR, ampG, ampB;
};

struct CliffordState {
    std::mt19937 rng;
    AttractorPreset from{};
    AttractorPreset to{};
    float morphT = 0.0f;
    float morphDuration = 20.0f;
    float wobbleT = 0.0f;
    float viewCenterX = 0.0f;
    float viewCenterY = 0.0f;
    float viewExtent = 2.2f;
    // Independent orbits on the same attractor, iterated side by side so their math overlaps.
    float x[ORBITS] = {};
    float y[ORBITS] = {};
    TrailBuffer trail;
    ULONGLONG lastTick = 0;
    bool initialized = false;
};

// sin(x) to within about 4e-6 for the few-radian arguments the attractor produces.
static inline float FastSin(float x) {
    constexpr float TWO_PI = 2.0f * CLIFFORD_PI;
    constexpr float HALF_PI = 0.5f * CLIFFORD_PI;
    const float turns = x * (1.0f / TWO_PI);
    x -= TWO_PI * static_cast<float>(static_cast<int>(turns + (turns >= 0.0f ? 0.5f : -0.5f)));
    if (x > HALF_PI) x = CLIFFORD_PI - x;
    else if (x < -HALF_PI) x = -CLIFFORD_PI - x;
    const float x2 = x * x;
    return x * (1.0f + x2 * (-1.0f / 6.0f + x2 * (1.0f / 120.0f + x2 * (-1.0f / 5040.0f + x2 * (1.0f / 362880.0f)))));
}

static inline float FastCos(float x) {
    return FastSin(x + 0.5f * CLIFFORD_PI);
}

static int PopCount64(uint64_t v) {
    int count = 0;
    while (v) {
        v &= (v - 1);
        ++count;
    }
    return count;
}

static bool ValidateAttractor(float a, float b, float c, float d,
                              float& outMinX, float& outMaxX, float& outMinY, float& outMaxY) {
    float x = 0.1f;
    float y = 0.1f;

    for (int i = 0; i < 100; ++i) {
        const float xn = sinf(a * y) + c * cosf(a * x);
        const float yn = sinf(b * x) + d * cosf(b * y);
        x = xn;
        y = yn;
    }

    float minX = x, maxX = x;
    float minY = y, maxY = y;
    float distSum = 0.0f;
    uint64_t occ[4] = { 0, 0, 0, 0 };

    for (int i = 0; i < 300; ++i) {
        const float xn = sinf(a * y) + c * cosf(a * x);
        const float yn = sinf(b * x) + d * cosf(b * y);
        distSum += fabsf(xn - x) + fabsf(yn - y);
        x = xn;
        y = yn;

        if (x < minX) minX = x;
        if (x > maxX) maxX = x;
        if (y < minY) minY = y;
        if (y > maxY) maxY = y;

        int gx = static_cast<int>((x + 3.2f) * (16.0f / 6.4f));
        int gy = static_cast<int>((y + 3.2f) * (16.0f / 6.4f));
        gx = std::clamp(gx, 0, 15);
        gy = std::clamp(gy, 0, 15);
        const int bit = gy * 16 + gx;
        occ[bit >> 6] |= (1ULL << (bit & 63));
    }

    const int occupiedCells = PopCount64(occ[0]) + PopCount64(occ[1]) + PopCount64(occ[2]) + PopCount64(occ[3]);
    const float spanX = maxX - minX;
    const float spanY = maxY - minY;

    outMinX = minX;
    outMaxX = maxX;
    outMinY = minY;
    outMaxY = maxY;

    return spanX >= 1.2f && spanY >= 1.2f && (distSum / 300.0f) >= 0.35f && occupiedCells >= 38;
}

static AttractorPreset MakePalette(std::mt19937& rng, float a, float b, float c, float d) {
    std::uniform_real_distribution<float> distHue(0.0f, 2.0f * CLIFFORD_PI);
    std::uniform_real_distribution<float> distSpread(0.8f, 2.2f);
    std::uniform_real_distribution<float> distAmpHi(12.0f, 16.0f);
    std::uniform_real_distribution<float> distAmpMid(8.0f, 13.0f);
    std::uniform_real_distribution<float> distAmpLo(5.0f, 10.0f);
    std::uniform_real_distribution<float> distBase(2.0f, 14.0f);

    const float h = distHue(rng);
    const float s = distSpread(rng);

    float amps[3] = { distAmpHi(rng), distAmpMid(rng), distAmpLo(rng) };
    const int rot = static_cast<int>(rng() % 3);

    AttractorPreset p{};
    p.a = a;
    p.b = b;
    p.c = c;
    p.d = d;
    p.phaseR = h;
    p.phaseG = h + s;
    p.phaseB = h + 2.0f * s;
    p.ampR = amps[rot % 3];
    p.ampG = amps[(rot + 1) % 3];
    p.ampB = amps[(rot + 2) % 3];
    p.baseR = distBase(rng);
    p.baseG = distBase(rng);
    p.baseB = distBase(rng);
    return p;
}

static AttractorPreset PickRandomAttractor(std::mt19937& rng,
                                           float& outMinX, float& outMaxX, float& outMinY, float& outMaxY) {
    std::uniform_real_distribution<float> distAB(1.25f, 2.25f);
    std::uniform_real_distribution<float> distCD(0.55f, 2.0f);

    for (int attempt = 0; attempt < 96; ++attempt) {
        const uint32_t signs = rng();
        const float a = distAB(rng) * ((signs & 1u) ? 1.0f : -1.0f);
        const float b = distAB(rng) * ((signs & 2u) ? 1.0f : -1.0f);
        const float c = distCD(rng) * ((signs & 4u) ? 1.0f : -1.0f);
        const float d = distCD(rng) * ((signs & 8u) ? 1.0f : -1.0f);

        if (ValidateAttractor(a, b, c, d, outMinX, outMaxX, outMinY, outMaxY)) {
            return MakePalette(rng, a, b, c, d);
        }
    }

    static constexpr float CURATED[8][4] = {
        { -1.4f,  1.6f,  1.0f,  0.7f },
        { -1.7f,  1.8f, -0.9f, -0.4f },
        {  1.5f, -1.8f,  1.6f,  0.9f },
        { -1.8f, -2.0f, -0.5f, -0.9f },
        {  1.7f,  1.7f,  0.6f,  1.2f },
        { -1.3f, -1.3f, -1.8f, -1.9f },
        {  1.6f, -1.4f, -1.3f,  1.5f },
        { -1.9f,  1.5f,  1.2f, -1.1f }
    };
    const size_t idx = rng() % 8;
    const float a = CURATED[idx][0];
    const float b = CURATED[idx][1];
    const float c = CURATED[idx][2];
    const float d = CURATED[idx][3];
    ValidateAttractor(a, b, c, d, outMinX, outMaxX, outMinY, outMaxY);
    return MakePalette(rng, a, b, c, d);
}

static inline float LerpF(float a, float b, float t) {
    return a + (b - a) * t;
}

} // namespace

void RenderClifford(HDC memDC, ScreenData* data, int width, int height, const RECT& rect) {
    if (width <= 0 || height <= 0) return;

    auto& state = data->GetCustomState<CliffordState>(20);

    if (!state.initialized) {
        std::random_device rd;
        const uint64_t tick = GetTickCount64();
        const uintptr_t ptr = reinterpret_cast<uintptr_t>(data);
        std::seed_seq seed{
            rd(),
            rd(),
            static_cast<uint32_t>(tick & 0xFFFFFFFFu),
            static_cast<uint32_t>(tick >> 32),
            static_cast<uint32_t>(ptr & 0xFFFFFFFFu),
            static_cast<uint32_t>((ptr >> 32) & 0xFFFFFFFFu)
        };
        state.rng.seed(seed);

        float minX = -2.0f, maxX = 2.0f, minY = -2.0f, maxY = 2.0f;
        state.from = PickRandomAttractor(state.rng, minX, maxX, minY, maxY);

        float dummyMinX, dummyMaxX, dummyMinY, dummyMaxY;
        state.to = PickRandomAttractor(state.rng, dummyMinX, dummyMaxX, dummyMinY, dummyMaxY);

        std::uniform_real_distribution<float> distDur(16.0f, 26.0f);
        state.morphDuration = distDur(state.rng);
        state.morphT = 0.0f;
        state.wobbleT = 0.0f;
        state.viewCenterX = (minX + maxX) * 0.5f;
        state.viewCenterY = (minY + maxY) * 0.5f;
        state.viewExtent = std::clamp((std::max)(maxX - minX, maxY - minY) * 0.5f, 0.8f, 3.5f);
        for (int k = 0; k < ORBITS; ++k) {
            state.x[k] = 0.1f + 0.07f * k;
            state.y[k] = 0.1f - 0.05f * k;
        }
        state.lastTick = tick;
        state.initialized = true;
    }

    const uint8_t fadeSpeed = 4;
    if (state.trail.Resize(width, height, fadeSpeed)) {
        state.lastTick = GetTickCount64();
    }
    uint32_t* px = state.trail.Pixels();

    const ULONGLONG now = GetTickCount64();
    const float dtSec = std::clamp(static_cast<float>(now - state.lastTick) / 1000.0f, 0.0f, 0.2f);
    state.lastTick = now;

    state.morphT += dtSec / state.morphDuration;
    state.wobbleT += dtSec * 0.25f;

    if (state.morphT >= 1.0f) {
        state.from = state.to;
        float dummyMinX, dummyMaxX, dummyMinY, dummyMaxY;
        state.to = PickRandomAttractor(state.rng, dummyMinX, dummyMaxX, dummyMinY, dummyMaxY);
        std::uniform_real_distribution<float> distDur(16.0f, 26.0f);
        state.morphDuration = distDur(state.rng);
        state.morphT = 0.0f;
    }

    const float u = state.morphT * state.morphT * (3.0f - 2.0f * state.morphT);

    const float a = LerpF(state.from.a, state.to.a, u) + 0.06f * sinf(state.wobbleT * 0.7f);
    const float b = LerpF(state.from.b, state.to.b, u) + 0.06f * cosf(state.wobbleT * 1.1f);
    const float c = LerpF(state.from.c, state.to.c, u) + 0.06f * sinf(state.wobbleT * 1.3f);
    const float d = LerpF(state.from.d, state.to.d, u) + 0.06f * cosf(state.wobbleT * 0.9f);

    const float phaseR = LerpF(state.from.phaseR, state.to.phaseR, u);
    const float phaseG = LerpF(state.from.phaseG, state.to.phaseG, u);
    const float phaseB = LerpF(state.from.phaseB, state.to.phaseB, u);
    const float ampR = LerpF(state.from.ampR, state.to.ampR, u);
    const float ampG = LerpF(state.from.ampG, state.to.ampG, u);
    const float ampB = LerpF(state.from.ampB, state.to.ampB, u);
    const float baseR = LerpF(state.from.baseR, state.to.baseR, u);
    const float baseG = LerpF(state.from.baseG, state.to.baseG, u);
    const float baseB = LerpF(state.from.baseB, state.to.baseB, u);

    float ox[ORBITS], oy[ORBITS];
    for (int k = 0; k < ORBITS; ++k) {
        ox[k] = state.x[k];
        oy[k] = state.y[k];
    }

    const int steps = 30000 / ORBITS;
    const float scale = (std::min)(width, height) * 0.42f / state.viewExtent;
    const float cx = width * 0.5f;
    const float cy = height * 0.5f;
    const float viewCX = state.viewCenterX;
    const float viewCY = state.viewCenterY;

    uint8_t lutR[256], lutG[256], lutB[256];
    constexpr float LUT_STEP = (2.0f * CLIFFORD_PI) / 256.0f;
    for (int i = 0; i < 256; ++i) {
        const float th = static_cast<float>(i) * LUT_STEP;
        const int r = static_cast<int>((sinf(th + phaseR) + 1.0f) * ampR + baseR);
        const int g = static_cast<int>((cosf(th + phaseG) + 1.0f) * ampG + baseG);
        const int b = static_cast<int>((sinf(th + phaseB) + 1.0f) * ampB + baseB);
        lutR[i] = static_cast<uint8_t>(r > 255 ? 255 : r);
        lutG[i] = static_cast<uint8_t>(g > 255 ? 255 : g);
        lutB[i] = static_cast<uint8_t>(b > 255 ? 255 : b);
    }
    constexpr float RAD_TO_IDX = 256.0f / (2.0f * CLIFFORD_PI);

    float fMinX = 1e9f, fMaxX = -1e9f;
    float fMinY = 1e9f, fMaxY = -1e9f;

    for (int i = 0; i < steps; ++i) {
        for (int k = 0; k < ORBITS; ++k) {
            const float x = ox[k];
            const float y = oy[k];
            const float xn = FastSin(a * y) + c * FastCos(a * x);
            const float yn = FastSin(b * x) + d * FastCos(b * y);
            ox[k] = xn;
            oy[k] = yn;

            if ((i & 3) == 0) {
                if (xn < fMinX) fMinX = xn;
                if (xn > fMaxX) fMaxX = xn;
                if (yn < fMinY) fMinY = yn;
                if (yn > fMaxY) fMaxY = yn;
            }

            const int sx = static_cast<int>(cx + (xn - viewCX) * scale);
            const int sy = static_cast<int>(cy + (yn - viewCY) * scale);

            if (sx >= 0 && sx < width && sy >= 0 && sy < height) {
                const int idx = sy * width + sx;
                const uint32_t col = px[idx];
                int pr = (col >> 16) & 0xFF;
                int pg = (col >> 8) & 0xFF;
                int pb = col & 0xFF;

                const int addR = lutR[static_cast<int>(xn * (1.5f * RAD_TO_IDX) + 4096.0f) & 255];
                const int addG = lutG[static_cast<int>(yn * (1.5f * RAD_TO_IDX) + 4096.0f) & 255];
                const int addB = lutB[static_cast<int>((xn * yn) * RAD_TO_IDX + 4096.0f) & 255];

                pr += addR; if (pr > 255) pr = 255;
                pg += addG; if (pg > 255) pg = 255;
                pb += addB; if (pb > 255) pb = 255;

                px[idx] = 0xFF000000u | (static_cast<uint32_t>(pr) << 16) | (static_cast<uint32_t>(pg) << 8) | static_cast<uint32_t>(pb);
                state.trail.Touch(sx, sy);
            }
        }
    }

    if ((fMaxX - fMinX) < 0.35f || (fMaxY - fMinY) < 0.35f) {
        state.morphT += dtSec * 0.35f;
        std::uniform_real_distribution<float> distPerturb(-1.0f, 1.0f);
        for (int k = 0; k < ORBITS; ++k) {
            ox[k] = distPerturb(state.rng);
            oy[k] = distPerturb(state.rng);
        }
    } else {
        const float targetCX = (fMinX + fMaxX) * 0.5f;
        const float targetCY = (fMinY + fMaxY) * 0.5f;
        const float targetExtent = std::clamp((std::max)(fMaxX - fMinX, fMaxY - fMinY) * 0.5f, 0.8f, 3.5f);
        state.viewCenterX = LerpF(state.viewCenterX, targetCX, 0.04f);
        state.viewCenterY = LerpF(state.viewCenterY, targetCY, 0.04f);
        state.viewExtent = LerpF(state.viewExtent, targetExtent, 0.04f);
    }

    for (int k = 0; k < ORBITS; ++k) {
        state.x[k] = ox[k];
        state.y[k] = oy[k];
    }

    const RECT shown = state.trail.PresentAndFade(memDC, rect.left, rect.top, data->fullRedraw);
    if (!data->fullRedraw) {
        data->MarkClean();
        data->MarkDirty(shown);
    }
}

REGISTER_SCREENSAVER(20, L"Clifford Attractor", "clifford", { "clifford", "attractor" }, WRAP_LEGACY(RenderClifford), {}, true);
