#include "framework.h"
#include "ScreensaverRegistry.h"
#include "ScreenData.h"
#include "GlyphAtlas.h"
#include "../settings/FireSettings.h"
#include <algorithm>
#include <string.h>
#include "Random.h"

struct FireState {
    int width = 0;
    int height = 0;
    std::vector<int> grid;
    std::vector<int> nextGrid;
    GlyphAtlas atlas;
    HFONT atlasFont = NULL;
    PixelCanvas canvas;
    float stepAccum = 0.0f;
};

void RenderFire(HDC memDC, ScreenData* data, int width, int height, const RECT& rect) {
    auto& state = data->GetCustomState<FireState>(13);

    SelectObject(memDC, data->hFont);

    TEXTMETRIC tm;
    GetTextMetrics(memDC, &tm);
    int cWidth = tm.tmAveCharWidth;
    int cHeight = tm.tmHeight;

    int widthInChars = width / cWidth;
    int heightInChars = height / cHeight;
    int size = widthInChars * heightInChars;

    if (state.width != widthInChars || state.height != heightInChars) {
        state.width = widthInChars;
        state.height = heightInChars;
        state.grid.assign(size + widthInChars + 1, 0);
        state.nextGrid.assign(size + widthInChars + 1, 0);
    }

    const float speed = std::clamp(g_FireSpeed, 0.25f, 3.0f);
    const float intensity = std::clamp(g_FireIntensity, 0.3f, 2.0f);
    const int wind = std::clamp(g_FireWind, -2, 2);
    const int sparks = (std::max)(1, static_cast<int>((state.width / 9.0f) * intensity));
    const int sparkHeat = static_cast<int>(65.0f * (0.65f + 0.35f * intensity));

    state.stepAccum += speed;
    while (state.stepAccum >= 1.0f) {
        state.stepAccum -= 1.0f;
        for (int i = 0; i < sparks; i++) {
            int r = Rand() % state.width;
            state.grid[r + state.width * (state.height - 1)] = sparkHeat;
        }

        if (wind == 0) {
            for (int i = 0; i < size; i++) {
                state.grid[i] = (state.grid[i] + state.grid[i + 1] +
                    state.grid[i + state.width] +
                    state.grid[i + state.width + 1]) / 4;
            }
        } else {
            const int w = state.width;
            const int h = state.height;
            for (int y = 0; y < h; ++y) {
                const int* curRow = state.grid.data() + y * w;
                const int* nxtRow = curRow + w;
                int* dstRow = state.nextGrid.data() + y * w;
                for (int x = 0; x < w; ++x) {
                    const int cur0 = curRow[x];
                    const int cur1 = (x + 1 < w) ? curRow[x + 1] : 0;
                    const int nx0 = x - wind;
                    const int nx1 = nx0 + 1;
                    const int bot0 = (nx0 >= 0 && nx0 < w) ? nxtRow[nx0] : 0;
                    const int bot1 = (nx1 >= 0 && nx1 < w) ? nxtRow[nx1] : 0;
                    dstRow[x] = (cur0 + cur1 + bot0 + bot1) / 4;
                }
            }
            std::fill(state.nextGrid.begin() + size, state.nextGrid.end(), 0);
            state.grid.swap(state.nextGrid);
        }
    }

    const char chars[] = " .:^*xsS#$";

    if (state.atlasFont != data->hFont) {
        state.atlas.Build(memDC, data->hFont, L' ', 95);
        state.atlasFont = data->hFont;
    }
    state.canvas.Begin(memDC, rect.left, rect.top, width, height);

    for (int i = 0; i < size - 1; i++) {
        int heat = state.grid[i];

        uint32_t color;
        if (heat > 15) color = 0x638FBD;
        else if (heat > 9) color = 0xFFFF55;
        else if (heat > 4) color = 0xFF5555;
        else color = 0x808080;

        int charIdx = (heat > 9) ? 9 : heat;
        char c = chars[charIdx];

        if (c != ' ') {
            state.atlas.Draw(state.canvas, (i % state.width) * cWidth, (i / state.width) * cHeight, c - ' ', color);
        }
    }

    state.canvas.End(memDC);
}

REGISTER_SCREENSAVER(
    13,
    L"ASCII Fire",
    "fire",
    { "fire", "flame" },
    WRAP_LEGACY(RenderFire),
    GetFireSettings()
);

