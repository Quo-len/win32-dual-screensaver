#include "ScreensaverRegistry.h"
#include <algorithm>
#include <cstdint>
#include "ScreenData.h"
#include "PixelCanvas.h"
#include "GlyphAtlas.h"
#include "../settings/DvdSettings.h"
#include <cmath> // Added for fabsf, cosf, sinf
#include "Random.h"

struct DvdState {
    float x = 0.0f;
    float y = 0.0f;
    float dx = 3.0f;
    float dy = 2.5f;
    int colorIndex = 0;
    GlyphAtlas atlas;
    FontSpec atlasFont;
};

void RenderDVD(const Frame& frame, ScreenData* data) {
    const int width = frame.width;
    const int height = frame.height;
    auto& state = data->GetCustomState<DvdState>(7);
    const char* logoText = "DVD";

    int dvdFontSize = (std::max)(50, height / 6);
    FontSpec font;
    font.height = dvdFontSize;
    font.weight = 900;
    font.quality = FontQuality::Antialiased;
    font.family = FontFamily::Swiss;
    font.face = "Impact";
    if (state.atlasFont != font) {
        state.atlas.Build(font, L'D', 'V' - 'D' + 1);
        state.atlasFont = font;
    }
    const FontMetrics fm = MeasureFont(font);

    int tw = 0;
    for (const char* c = logoText; *c; ++c) tw += state.atlas.Advance(*c - 'D');

    int visualHeight = fm.ascent - fm.internalLeading;

    if (state.x == 0 && state.y == 0) {
        state.x = (float)(Rand() % (std::max)(1, width - tw));
        state.y = (float)(Rand() % (std::max)(1, height - visualHeight));
        
        // Ensure angle is not perfectly horizontal or vertical 
        int angleDegree = 0;
        do {
            angleDegree = Rand() % 360;
        } while (angleDegree % 90 == 0);

        float angle = (float)angleDegree * 3.14159f / 180.0f;
        extern float g_DvdSpeed;
        state.dx = cosf(angle) * g_DvdSpeed;
        state.dy = sinf(angle) * g_DvdSpeed;
    }

    state.x += state.dx;
    state.y += state.dy;

    bool bounced = false;

    // Fixed: Replaced int abs() with float fabsf() to prevent precision truncation to 0
    if (state.x <= 0) {
        state.x = 0; state.dx = fabsf(state.dx); bounced = true;
    }
    else if (state.x + tw >= width) {
        state.x = (float)(width - tw); state.dx = -fabsf(state.dx); bounced = true;
    }

    if (state.y <= 0) {
        state.y = 0;
        state.dy = fabsf(state.dy);
        bounced = true;
    }
    else if (state.y + visualHeight >= height) {
        state.y = (float)(height - visualHeight);
        state.dy = -fabsf(state.dy);
        bounced = true;
    }

    if (bounced) {
        state.colorIndex = (state.colorIndex + 1) % 6;
    }

    static constexpr uint32_t COLORS[6] = {
        0xFF3232, 0x32FF32, 0x6464FF,
        0xFFFF32, 0xFF32FF, 0x32FFFF
    };

    PixelCanvas canvas;
    canvas.Begin(frame, 0, 0, width, height);
    state.atlas.DrawString(canvas, (int)state.x, (int)state.y - fm.internalLeading, logoText, COLORS[state.colorIndex]);
}

REGISTER_SCREENSAVER(
    7,
    L"Bouncing DVD Logo",
    "dvd",
    { "dvd" },
    WRAP_FRAME(RenderDVD),
    GetDvdSettings()
);