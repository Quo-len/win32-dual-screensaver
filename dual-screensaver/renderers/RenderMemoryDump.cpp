#include "framework.h"
#include "ScreensaverRegistry.h"
#include "ScreenData.h"
#include "PixelCanvas.h"
#include "Settings.h"
#include "GlyphAtlas.h"

struct MemoryDumpState {
    uint64_t baseAddress = 0x00007FF000000000;
    int scrollDelay = 0;
    bool fontReady = false;
    int lastWidth = 0;
    int lastHeight = 0;
    int cWidth = 0;
    int cHeight = 0;
    GlyphAtlas atlas;
    PixelCanvas canvas;
};

void RenderMemoryDump(const Frame& frame, ScreenData* data) {
    const int width = frame.width;
    const int height = frame.height;
    auto& state = data->GetCustomState<MemoryDumpState>(14);

    if (state.lastWidth != width || state.lastHeight != height || !state.fontReady) {
        int fontHeight = (width / 78) * 2;
        if (fontHeight < 8) fontHeight = 8;

        FontSpec font = TerminalFont(fontHeight);
        font.quality = FontQuality::ClearType;
        const FontMetrics fm = MeasureFont(font);
        state.cWidth = fm.charWidth > 0 ? fm.charWidth : 8;
        state.cHeight = fm.height > 0 ? fm.height : 16;

        state.atlas.Build(font, L' ', 95);
        state.fontReady = true;
        state.lastWidth = width;
        state.lastHeight = height;
    }

    if (++state.scrollDelay > 1) {
        state.baseAddress += 16;
        state.scrollDelay = 0;
    }

    int cWidth = state.cWidth;
    int cHeight = state.cHeight;

    int lines = height / cHeight;
    if (lines == 0) lines = 1;

    int startX = (width - (78 * cWidth)) / 2;
    if (startX < 0) startX = 0;

    static const char HEX[] = "0123456789abcdef";
    uint32_t seed = (uint32_t)(state.baseAddress ^ (state.baseAddress >> 32));
    uint64_t currentAddr = state.baseAddress;

    state.canvas.Begin(frame, 0, 0, width, height);

    for (int i = 0; i < lines; i++) {
        int yPos = (lines > 1) ? (i * (height - cHeight) / (lines - 1)) : 0;

        uint32_t addrLow = static_cast<uint32_t>(currentAddr & 0xFFFFFFFF);
        for (int k = 0; k < 8; ++k) {
            char ch = HEX[(addrLow >> ((7 - k) * 4)) & 0xF];
            state.atlas.Draw(state.canvas, startX + k * cWidth, yPos, ch - ' ', 0x969696);
        }

        state.atlas.Draw(state.canvas, startX + 60 * cWidth, yPos, '|' - ' ', 0x969696);
        for (int j = 0; j < 16; j++) {
            seed = seed * 1664525 + 1013904223;
            unsigned char b = (unsigned char)(seed >> 24);

            int hexCol = (j < 8) ? (10 + j * 3) : (35 + (j - 8) * 3);
            state.atlas.Draw(state.canvas, startX + hexCol * cWidth, yPos, HEX[b >> 4] - ' ', 0xF0F0F0);
            state.atlas.Draw(state.canvas, startX + (hexCol + 1) * cWidth, yPos, HEX[b & 0xF] - ' ', 0xF0F0F0);

            char asciiCh = (b >= 32 && b <= 126) ? static_cast<char>(b) : '.';
            state.atlas.Draw(state.canvas, startX + (61 + j) * cWidth, yPos, asciiCh - ' ', 0x969696);
        }
        state.atlas.Draw(state.canvas, startX + 77 * cWidth, yPos, '|' - ' ', 0x969696);

        currentAddr += 16;
    }

}

REGISTER_SCREENSAVER(
    14,
    L"Hex Memory Dump",
    "memory",
    { "memory", "hex", "dump" },
    WRAP_FRAME(RenderMemoryDump),
    {}
);