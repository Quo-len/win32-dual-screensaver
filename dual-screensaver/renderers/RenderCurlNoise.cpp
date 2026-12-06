#include "framework.h"
#include "ScreensaverRegistry.h"
#include "ScreenData.h"
#include "Settings.h"
#include "../settings/CurlSettings.h"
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

struct CurlState {
    std::vector<FlowParticle> flowParticles;
    float flowZOff = 0.0f;
    int perm[512] = { 0 };
    bool initialized = false;
};

static const uint32_t* GetCurlHueLut() {
    static uint32_t lut[256];
    static bool built = []() {
        for (int i = 0; i < 256; ++i) {
            float t = static_cast<float>(i) / 256.0f;
            int r = static_cast<int>((sinf(t * 6.28318f) * 0.5f + 0.5f) * 200.0f) + 55;
            int g = static_cast<int>((sinf(t * 6.28318f + 2.09439f) * 0.5f + 0.5f) * 200.0f) + 55;
            int b = static_cast<int>((sinf(t * 6.28318f + 4.18879f) * 0.5f + 0.5f) * 200.0f) + 55;
            lut[i] = 0xFF000000u | (static_cast<uint32_t>(r) << 16) | (static_cast<uint32_t>(g) << 8) | static_cast<uint32_t>(b);
        }
        return true;
    }();
    (void)built;
    return lut;
}

void RenderCurlNoise(const Frame& frame, ScreenData* data) {
    const int width = frame.width;
    const int height = frame.height;
    if (width <= 0 || height <= 0) return;

    auto& state = data->GetCustomState<CurlState>(21);

    if (data->cols != width || data->rows != height || data->pixels.empty() || (int)state.flowParticles.size() != g_CurlCount || !state.initialized) {
        data->cols = width;
        data->rows = height;
        data->pixels.assign(width * height, 0xFF000000);

        int numParticles = g_CurlCount;
        if (numParticles <= 0) numParticles = 1000;

        state.flowParticles.resize(numParticles);
        for (auto& p : state.flowParticles) {
            p.x = (float)(Rand() % width);
            p.y = (float)(Rand() % height);
            p.prev_x = p.x;
            p.prev_y = p.y;
            p.life = Rand() % 300 + 50;
        }

        // Initialize perlin permutations
        initPerlin(NowMs32(), state.perm);
        state.initialized = true;
    }

    uint32_t* px = data->pixels.data();

    // Fade the background slightly each frame for the trailing effect
    const uint8_t fadeSpeed = 4;

    // Slowly move forward in the Z axis of the noise field
    state.flowZOff += 0.001f;

    // We'll use PerlinScale for the spatial frequency
    // If it's too small, the curl will look flat, so we boost it a bit specifically for curl
    float scale = g_PerlinScale * 2.0f;
    float speed = g_PerlinSpeed;
    const uint32_t* hueLut = GetCurlHueLut();

    int particleCount = (int)state.flowParticles.size();
    for (int i = 0; i < particleCount; i++) {
        auto& p = state.flowParticles[i];

        float nx = p.x * scale;
        float ny = p.y * scale;

        float dx = 0.0f, dy = 0.0f;
        perlinGrad2D(nx, ny, state.flowZOff, state.perm, dx, dy);

        // Curl is (dy, -dx)
        float vx = dy;
        float vy = -dx;

        // Normalize velocity to keep particle speed consistent
        float len = sqrtf(vx * vx + vy * vy);
        if (len > 0.0001f) {
            vx /= len;
            vy /= len;
        }

        // Apply velocity
        p.x += vx * speed * 3.0f;
        p.y += vy * speed * 3.0f;

        // Decrease life
        p.life--;
        
        // Out of bounds or dead
        if (p.x < 0 || p.x >= width || p.y < 0 || p.y >= height || p.life <= 0) {
            p.x = (float)(Rand() % width);
            p.y = (float)(Rand() % height);
            p.prev_x = p.x;
            p.prev_y = p.y;
            p.life = Rand() % 300 + 50;
        }

        int ix = (int)p.x;
        int iy = (int)p.y;

        if (ix >= 0 && ix < width && iy >= 0 && iy < height) {
            float angle = atan2f(vy, vx);
            int lutIdx = static_cast<int>((angle + 3.14159265f) * (256.0f / 6.2831853f)) & 255;
            px[iy * width + ix] = hueLut[lutIdx];
        }

        p.prev_x = p.x;
        p.prev_y = p.y;
    }

    PresentAndFadePixels(frame, 0, 0, px, width, height, fadeSpeed);
}

REGISTER_SCREENSAVER(21, L"Curl Noise Particles", "curl", { "curl", "noise", "particles" }, WRAP_FRAME(RenderCurlNoise), GetCurlSettings(), true);
