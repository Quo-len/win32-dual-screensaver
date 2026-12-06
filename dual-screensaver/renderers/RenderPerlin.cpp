#include "framework.h"
#include "ScreensaverRegistry.h"
#include "ScreenData.h"
#include "Settings.h"
#include "../settings/PerlinSettings.h"
#include "../utils/Perlin.h"
#include "PixelCanvas.h"
#include <math.h>
#include "Random.h"
#include "Clock.h"

struct FlowParticle {
    float x, y;
    float prev_x, prev_y;
    int life;
};

struct PerlinState {
    std::vector<FlowParticle> flowParticles;
    float flowZOff = 0.0f;
    int perm[512] = { 0 };
    bool initialized = false;
};

void RenderPerlin(const Frame& frame, ScreenData* data) {
    const int width = frame.width;
    const int height = frame.height;
    if (width <= 0 || height <= 0) return;

    auto& state = data->GetCustomState<PerlinState>(12);
    if (!state.initialized) {
        initPerlin((unsigned int)NowMs(), state.perm);
        state.initialized = true;
    }

    if (data->cols != width || data->rows != height || data->pixels.empty()) {
        data->cols = width;
        data->rows = height;
        data->pixels.assign(width * height, 0xFF000000);

        int numParticles = (width * height) / 500;
        if (numParticles > 8000) numParticles = 8000;

        state.flowParticles.resize(numParticles);
        for (auto& p : state.flowParticles) {
            p.x = (float)(Rand() % width);
            p.y = (float)(Rand() % height);
            p.prev_x = p.x;
            p.prev_y = p.y;
            p.life = Rand() % 200 + 50;
        }
    }

    const uint8_t fadeSpeed = 6;

    state.flowZOff += 0.003f;
    const float PI = 3.14159265358979323846f;

    int particleCount = (int)state.flowParticles.size();

    int steps = (int)ceilf(g_PerlinSpeed);
    float stepFraction = g_PerlinSpeed / (float)steps;

    for (int i = 0; i < particleCount; i++) {
        auto& p = state.flowParticles[i];

        float noiseVal = perlin(p.x * g_PerlinScale, p.y * g_PerlinScale, state.flowZOff, state.perm);
        float angle = noiseVal * PI * 4.0f;

        float vx = cosf(angle);
        float vy = sinf(angle);

        int r = (int)((vx + 1.0f) * 55.0f) + 130;
        int g = (int)((vy + 1.0f) * 20.0f) + 10;
        if (r > 255) r = 255;
        if (g > 255) g = 255;
        const uint32_t col = 0xFF000000u | (r << 16) | (g << 8) | 250u;

        for (int step = 0; step < steps; ++step) {
            p.x += vx * 2.5f * stepFraction;
            p.y += vy * 2.5f * stepFraction;

            int ix = (int)p.x;
            int iy = (int)p.y;

            if (ix >= 0 && ix < width && iy >= 0 && iy < height) {
                data->pixels[iy * width + ix] = col;
            }
        }

        p.life -= steps;

        if (p.x < 0 || p.x >= width || p.y < 0 || p.y >= height || p.life <= 0) {
            p.x = (float)(Rand() % width);
            p.y = (float)(Rand() % height);
            p.prev_x = p.x;
            p.prev_y = p.y;
            p.life = Rand() % 200 + 50;
        }
        else {
            p.prev_x = p.x;
            p.prev_y = p.y;
        }
    }

    PresentAndFadePixels(frame, 0, 0, data->pixels.data(), width, height, fadeSpeed);
}

REGISTER_SCREENSAVER(
    12,
    L"Perlin Flow Field",
    "perlin",
    { "perlin", "flow" },
    WRAP_FRAME(RenderPerlin),
    GetPerlinSettings(),
    true
);