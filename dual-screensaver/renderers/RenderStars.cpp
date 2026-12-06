#include "framework.h"
#include "ScreensaverRegistry.h"
#include "ScreenData.h"
#include "../settings/StarSettings.h"
#include "ColorTheme.h"
#include "PixelCanvas.h"
#include <algorithm>
#include <cmath>
#include <vector>
#include "Random.h"

struct StarState {
    struct Star { float x, y, z; };
    std::vector<Star> stars;
    PixelCanvas canvas;
};

static inline void PlotStarPixel(PixelCanvas& canvas, int x, int y, int w, int h, uint32_t col) {
    if (x >= 0 && x < w && y >= 0 && y < h) {
        canvas.Row(y)[x] = 0xFF000000u | col;
    }
}

static void DrawStarStreak(PixelCanvas& canvas, int x0, int y0, int x1, int y1,
                           int w, int h, int theme, uint8_t headBr) {
    int dx = abs(x1 - x0);
    int dy = abs(y1 - y0);
    int sx = (x0 < x1) ? 1 : -1;
    int sy = (y0 < y1) ? 1 : -1;
    int err = dx - dy;
    int total = (std::max)(1, (std::max)(dx, dy));
    int step = 0;

    while (true) {
        const uint8_t br = static_cast<uint8_t>((headBr * (20 + (235 * step) / total)) / 255);
        uint32_t col = (theme == COLOR_THEME_DEFAULT)
            ? ((static_cast<uint32_t>(br) << 16) | (static_cast<uint32_t>(br) << 8) | br)
            : ScaleColorTheme(theme, br, 0xFFFFFF);
        PlotStarPixel(canvas, x0, y0, w, h, col);

        if (x0 == x1 && y0 == y1) break;
        int e2 = 2 * err;
        if (e2 > -dy) { err -= dy; x0 += sx; }
        if (e2 < dx)  { err += dx; y0 += sy; }
        ++step;
    }
}

void RenderStars(HDC memDC, ScreenData* data, int width, int height, const RECT& rect) {
    if (width <= 0 || height <= 0) return;
    auto& state = data->GetCustomState<StarState>(6);

    const size_t targetCount = static_cast<size_t>(std::clamp(g_StarCount, 100, 3000));
    if (state.stars.size() != targetCount) {
        const size_t prevSize = state.stars.size();
        state.stars.resize(targetCount);
        for (size_t i = prevSize; i < targetCount; ++i) {
            state.stars[i].x = static_cast<float>((Rand() % 4000) - 2000);
            state.stars[i].y = static_cast<float>((Rand() % 4000) - 2000);
            state.stars[i].z = static_cast<float>((Rand() % 2000) + 1);
        }
    }

    const float speed = 8.0f * std::clamp(g_StarSpeed, 0.2f, 5.0f);
    const float streakFactor = std::clamp(g_StarStreaks, 0.0f, 3.0f);
    const int theme = g_StarTheme;
    const int halfW = width / 2;
    const int halfH = height / 2;

    state.canvas.Begin(memDC, rect.left, rect.top, width, height);

    for (auto& s : state.stars) {
        s.z -= speed;
        if (s.z <= 1.0f) {
            s.x = static_cast<float>((Rand() % 4000) - 2000);
            s.y = static_cast<float>((Rand() % 4000) - 2000);
            s.z = 2000.0f;
        }

        const int px = static_cast<int>((s.x / s.z) * 150.0f) + halfW;
        const int py = static_cast<int>((s.y / s.z) * 150.0f) + halfH;

        if (px >= 0 && px < width && py >= 0 && py < height) {
            const int br = std::clamp(255 - static_cast<int>((s.z / 2000.0f) * 255.0f), 0, 255);
            const uint8_t uBr = static_cast<uint8_t>(br);
            uint32_t col;
            if (theme == COLOR_THEME_DEFAULT) {
                col = (static_cast<uint32_t>(uBr) << 16) | (static_cast<uint32_t>(uBr) << 8) | uBr;
            } else {
                col = (s.z < 400.0f)
                    ? GetColorThemeHighlight(theme, 0xFFFFFF)
                    : ScaleColorTheme(theme, uBr, 0xFFFFFF);
            }

            if (streakFactor > 0.01f) {
                const float tailZ = (std::min)(2000.0f, s.z + speed * (1.0f + streakFactor * 3.5f));
                const int tx = static_cast<int>((s.x / tailZ) * 150.0f) + halfW;
                const int ty = static_cast<int>((s.y / tailZ) * 150.0f) + halfH;
                DrawStarStreak(state.canvas, tx, ty, px, py, width, height, theme, uBr);
                if (s.z < 500.0f) {
                    PlotStarPixel(state.canvas, px + 1, py, width, height, col);
                    PlotStarPixel(state.canvas, px, py + 1, width, height, col);
                }
            } else {
                PlotStarPixel(state.canvas, px, py, width, height, col);
                if (s.z < 500.0f) {
                    PlotStarPixel(state.canvas, px + 1, py, width, height, col);
                    PlotStarPixel(state.canvas, px, py + 1, width, height, col);
                    PlotStarPixel(state.canvas, px + 1, py + 1, width, height, col);
                }
            }
        }
    }

    state.canvas.End(memDC);
}

REGISTER_SCREENSAVER(
    6,
    L"3D Starfield",
    "stars",
    { "stars", "starfield", "3dstars" },
    WRAP_LEGACY(RenderStars),
    GetStarSettings()
);
