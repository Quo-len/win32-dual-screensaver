#include "framework.h"
#include "ScreensaverRegistry.h"
#include "ScreenData.h"
#include "PixelCanvas.h"
#include <math.h>

#ifndef max
#define max(a,b) (((a) > (b)) ? (a) : (b))
#endif

struct CliffordState {
    double t = 0.0;
    double x = 0.1;
    double y = 0.1;
    DWORD lastTick = 0;
};

void RenderClifford(HDC memDC, ScreenData* data, int width, int height, const RECT& rect) {
    if (width <= 0 || height <= 0) return;

    auto& state = data->GetCustomState<CliffordState>(20);

    if (data->cols != width || data->rows != height || data->pixels.empty()) {
        data->cols = width;
        data->rows = height;
        data->pixels.assign(width * height, 0xFF000000);
        state.t = 0.0;
        state.x = 0.1;
        state.y = 0.1;
        state.lastTick = GetTickCount();
    }

    uint32_t* px = data->pixels.data();
    const uint8_t fadeSpeed = 4; // slow fade for trails

    // Time-based parameter animation
    DWORD now = GetTickCount();
    double dtMs = (double)(int)(now - state.lastTick);
    state.lastTick = now;
    if (dtMs < 0.0) dtMs = 0.0;
    if (dtMs > 200.0) dtMs = 200.0;

    state.t += dtMs * 0.0001; // extremely slow change
    float t = (float)state.t;

    // Mutating parameters A, B, C, D
    float a = 1.4f + 0.3f * sinf(t * 0.7f);
    float b = 1.7f + 0.3f * cosf(t * 1.1f);
    float c = 1.1f + 0.3f * sinf(t * 1.3f);
    float d = 0.8f + 0.3f * cosf(t * 0.9f);

    // Approximate bounding box based on C and D
    float extX = 1.0f + fabsf(c) + 0.2f;
    float extY = 1.0f + fabsf(d) + 0.2f;

    float x = (float)state.x;
    float y = (float)state.y;

    int iters = 30000; // Lower iterations to maintain frame rate and prevent blowing out colors
    
    // Scale and center points
    float scale = (width < height ? width : height) / (2.0f * max(extX, extY));
    float cx = width * 0.5f;
    float cy = height * 0.5f;

    for (int i = 0; i < iters; i++) {
        // Clifford map equation
        float xnew = sinf(a * y) + c * cosf(a * x);
        float ynew = sinf(b * x) + d * cosf(b * y);
        x = xnew; y = ynew;

        int sx = (int)(cx + x * scale);
        int sy = (int)(cy + y * scale);

        if (sx >= 0 && sx < width && sy >= 0 && sy < height) {
            int idx = sy * width + sx;
            uint32_t col = px[idx];
            int pr = (col >> 16) & 0xFF;
            int pg = (col >> 8) & 0xFF;
            int pb = col & 0xFF;

            // Subtle additive blending to create a soft, glowing, smooth trail
            int addR = (int)((sinf(x * 1.5f) + 1.0f) * 12.0f) + 2;
            int addG = (int)((cosf(y * 1.5f) + 1.0f) * 12.0f) + 2;
            int addB = (int)((sinf(x * y) + 1.0f) * 10.0f) + 15;

            pr += addR; if (pr > 255) pr = 255;
            pg += addG; if (pg > 255) pg = 255;
            pb += addB; if (pb > 255) pb = 255;

            px[idx] = 0xFF000000 | (pr << 16) | (pg << 8) | pb;
        }
    }
    
    // Save state for next frame to continue orbit
    state.x = x;
    state.y = y;

    PresentAndFadePixels(memDC, 0, 0, px, width, height, fadeSpeed);
}

REGISTER_SCREENSAVER(20, L"Clifford Attractor", "clifford", { "clifford", "attractor" }, WRAP_LEGACY(RenderClifford), {});
