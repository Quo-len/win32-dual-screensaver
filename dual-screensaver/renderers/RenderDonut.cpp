#include "framework.h"
#include "ScreensaverRegistry.h"
#include "ScreenData.h"
#include "PixelCanvas.h"
#include "GlyphAtlas.h"
#include "Settings.h"
#include "../settings/DonutSettings.h"
#include <math.h>
#include <vector>

struct DonutState {
    float A = 0.0f;
    float B = 0.0f;

    // Sin/cos of the fixed torus sweep angles, computed once
    std::vector<float> sinI, cosI, sinJ, cosJ;

    // Per-frame scratch buffers, reused between frames
    std::vector<float> z;
    std::vector<char> b;

    GlyphAtlas atlas;
    FontSpec atlasFont;
    CenteredTextBlock layout;
    PixelCanvas canvas;
};

static void BuildSweepTable(float step, std::vector<float>& sins, std::vector<float>& coss) {
    sins.clear();
    coss.clear();
    for (float a = 0; a < 6.28f; a += step) {
        sins.push_back(static_cast<float>(sin(a)));
        coss.push_back(static_cast<float>(cos(a)));
    }
}

void RenderDonut(const Frame& frame, ScreenData* data) {
    const int width = frame.width;
    const int height = frame.height;
    auto& state = data->GetCustomState<DonutState>(0);

    const FontMetrics fm = MeasureFont(data->termFont);

    int W = width / fm.charWidth;
    int H = height / fm.height;
    if (W <= 0) W = 1;
    if (H <= 0) H = 1;

    if (state.sinI.empty()) {
        BuildSweepTable(0.02f, state.sinI, state.cosI);
        BuildSweepTable(0.07f, state.sinJ, state.cosJ);
    }

    std::vector<float>& z = state.z;
    std::vector<char>& b = state.b;
    z.assign(W * H, 0.0f);
    b.assign(W * H, ' ');

    float K2 = g_DonutSize + g_DonutDistance;
    float proj_scale = (g_DonutSize + 3.0f) / (g_DonutSize + 1.0f);
    float x_mult = W * 0.225f * proj_scale;
    float y_mult = H * 0.409f * proj_scale;

    const float e = static_cast<float>(sin(state.A)), g = static_cast<float>(cos(state.A));
    const float m = static_cast<float>(cos(state.B)), n = static_cast<float>(sin(state.B));
    const size_t countI = state.sinI.size();
    const size_t countJ = state.sinJ.size();

    for (size_t jj = 0; jj < countJ; ++jj) {
        const float d = state.cosJ[jj], f = state.sinJ[jj];
        const float h = d + g_DonutSize;
        for (size_t ii = 0; ii < countI; ++ii) {
            float c = state.sinI[ii];
            float D = 1 / (c * h * e + f * g + K2);
            float l = state.cosI[ii];
            float t = c * h * g - f * e;

            int x = (W / 2) + (int)(x_mult * D * (l * h * m - t * n));
            int y = (H / 2) + (int)(y_mult * D * (l * h * n + t * m));
            int o = x + W * y;
            int N = (int)(8 * ((f * e - c * d * g) * m - c * d * e - f * g - l * d * n));

            if (y >= 0 && y < H && x >= 0 && x < W && D > z[o]) {
                z[o] = D;
                b[o] = ".,-~:;=!*#$@"[N > 0 ? N : 0];
            }
        }
    }

    if (state.atlasFont != data->termFont) {
        state.atlas.Build(data->termFont, L' ', 95);
        state.atlasFont = data->termFont;
    }
    state.layout.Update(data->termFont, frame.Bounds(), W, H);
    state.canvas.Begin(frame, 0, 0, width, height);

    // Blank cells are background either way
    for (int row = 0; row < H; row++) {
        const char* line = &b[row * W];
        const int y = state.layout.y + row * fm.height;
        for (int col = 0; col < W; col++) {
            if (line[col] != ' ') state.atlas.Draw(state.canvas, state.layout.x + col * fm.charWidth, y, line[col] - ' ', 0x00FF00);
        }
    }

    state.A += g_ASpeed;
    state.B += g_BSpeed;
}

REGISTER_SCREENSAVER(
    0,
    L"Donut",
    "donut",
    { "donut" },
    WRAP_FRAME(RenderDonut),
    GetDonutSettings()
);
