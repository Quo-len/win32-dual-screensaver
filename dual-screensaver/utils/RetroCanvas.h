#pragma once
#include <cstdint>

// A low-resolution 0xAARRGGBB pixel buffer of the arcade-style savers, with clipped drawing and
// a 5x7 arcade font. A saver's state converts to it implicitly, so `PutPixel(state, x, y, color)`
// works on the state directly:
//     operator RetroCanvas() { return { fb.data(), virtualW, virtualH }; }
struct RetroCanvas {
    uint32_t* px;
    int w;
    int h;
};

inline void PutPixel(RetroCanvas c, int x, int y, uint32_t color) {
    if (x >= 0 && x < c.w && y >= 0 && y < c.h) c.px[y * c.w + x] = color;
}

// Lines and rectangles include both end points, in either order, clipped to the buffer.
void DrawHLine(RetroCanvas c, int x1, int x2, int y, uint32_t color);
void DrawVLine(RetroCanvas c, int x, int y1, int y2, uint32_t color);
void FillRect(RetroCanvas c, int x1, int y1, int x2, int y2, uint32_t color);

// Rows of a 5x7 glyph, bit 4 the left column: digits, capitals and !%()*+,-./:<>^|. Any other
// character, lower case included, is blank.
const uint8_t* RetroGlyph(char c);

// Draws one character, or a string advancing 6 pixels per character, each font pixel as a
// scale x scale block.
void DrawRetroChar(RetroCanvas c, int x, int y, char ch, uint32_t color, int scale = 1);
void DrawRetroText(RetroCanvas c, int x, int y, const char* text, uint32_t color, int scale = 1);
