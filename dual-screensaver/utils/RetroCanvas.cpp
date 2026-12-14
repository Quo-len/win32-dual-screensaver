#include "RetroCanvas.h"
#include <algorithm>
#include <utility>

void DrawHLine(RetroCanvas c, int x1, int x2, int y, uint32_t color) {
    if (y < 0 || y >= c.h) return;
    if (x1 > x2) std::swap(x1, x2);
    x1 = (std::max)(0, x1);
    x2 = (std::min)(c.w - 1, x2);
    uint32_t* row = c.px + y * c.w;
    for (int x = x1; x <= x2; ++x) row[x] = color;
}

void DrawVLine(RetroCanvas c, int x, int y1, int y2, uint32_t color) {
    if (x < 0 || x >= c.w) return;
    if (y1 > y2) std::swap(y1, y2);
    y1 = (std::max)(0, y1);
    y2 = (std::min)(c.h - 1, y2);
    for (int y = y1; y <= y2; ++y) c.px[y * c.w + x] = color;
}

void FillRect(RetroCanvas c, int x1, int y1, int x2, int y2, uint32_t color) {
    if (x1 > x2) std::swap(x1, x2);
    if (y1 > y2) std::swap(y1, y2);
    x1 = (std::max)(0, x1);
    y1 = (std::max)(0, y1);
    x2 = (std::min)(c.w - 1, x2);
    y2 = (std::min)(c.h - 1, y2);
    for (int y = y1; y <= y2; ++y) {
        uint32_t* row = c.px + y * c.w;
        for (int x = x1; x <= x2; ++x) row[x] = color;
    }
}

void DrawNeonBorder(RetroCanvas c, int x1, int y1, int x2, int y2, uint32_t outer, uint32_t inner) {
    DrawHLine(c, x1 + 2, x2 - 2, y1, outer);
    DrawHLine(c, x1 + 2, x2 - 2, y2, outer);
    DrawVLine(c, x1, y1 + 2, y2 - 2, outer);
    DrawVLine(c, x2, y1 + 2, y2 - 2, outer);
    PutPixel(c, x1 + 1, y1 + 1, outer);
    PutPixel(c, x2 - 1, y1 + 1, outer);
    PutPixel(c, x1 + 1, y2 - 1, outer);
    PutPixel(c, x2 - 1, y2 - 1, outer);

    const int ix1 = x1 + 2, iy1 = y1 + 2, ix2 = x2 - 2, iy2 = y2 - 2;
    DrawHLine(c, ix1 + 1, ix2 - 1, iy1, inner);
    DrawHLine(c, ix1 + 1, ix2 - 1, iy2, inner);
    DrawVLine(c, ix1, iy1 + 1, iy2 - 1, inner);
    DrawVLine(c, ix2, iy1 + 1, iy2 - 1, inner);
}

const uint8_t* RetroGlyph(char c) {
    static const uint8_t GLYPH_BLANK[7] = { 0 };
    switch (c) {
    case '0': { static const uint8_t g[7] = { 0x1F, 0x11, 0x13, 0x15, 0x19, 0x11, 0x1F }; return g; }
    case '1': { static const uint8_t g[7] = { 0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x0E }; return g; }
    case '2': { static const uint8_t g[7] = { 0x1F, 0x01, 0x01, 0x1F, 0x10, 0x10, 0x1F }; return g; }
    case '3': { static const uint8_t g[7] = { 0x1F, 0x01, 0x01, 0x1F, 0x01, 0x01, 0x1F }; return g; }
    case '4': { static const uint8_t g[7] = { 0x11, 0x11, 0x11, 0x1F, 0x01, 0x01, 0x01 }; return g; }
    case '5': { static const uint8_t g[7] = { 0x1F, 0x10, 0x10, 0x1F, 0x01, 0x01, 0x1F }; return g; }
    case '6': { static const uint8_t g[7] = { 0x1F, 0x10, 0x10, 0x1F, 0x11, 0x11, 0x1F }; return g; }
    case '7': { static const uint8_t g[7] = { 0x1F, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08 }; return g; }
    case '8': { static const uint8_t g[7] = { 0x1F, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x1F }; return g; }
    case '9': { static const uint8_t g[7] = { 0x1F, 0x11, 0x11, 0x1F, 0x01, 0x01, 0x1F }; return g; }
    case 'A': { static const uint8_t g[7] = { 0x0E, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11 }; return g; }
    case 'B': { static const uint8_t g[7] = { 0x1E, 0x11, 0x11, 0x1E, 0x11, 0x11, 0x1E }; return g; }
    case 'C': { static const uint8_t g[7] = { 0x0F, 0x10, 0x10, 0x10, 0x10, 0x10, 0x0F }; return g; }
    case 'D': { static const uint8_t g[7] = { 0x1E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x1E }; return g; }
    case 'E': { static const uint8_t g[7] = { 0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x1F }; return g; }
    case 'F': { static const uint8_t g[7] = { 0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x10 }; return g; }
    case 'G': { static const uint8_t g[7] = { 0x0F, 0x10, 0x10, 0x17, 0x11, 0x11, 0x0F }; return g; }
    case 'H': { static const uint8_t g[7] = { 0x11, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11 }; return g; }
    case 'I': { static const uint8_t g[7] = { 0x0E, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0E }; return g; }
    case 'J': { static const uint8_t g[7] = { 0x01, 0x01, 0x01, 0x01, 0x11, 0x11, 0x0E }; return g; }
    case 'K': { static const uint8_t g[7] = { 0x11, 0x12, 0x14, 0x18, 0x14, 0x12, 0x11 }; return g; }
    case 'L': { static const uint8_t g[7] = { 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x1F }; return g; }
    case 'M': { static const uint8_t g[7] = { 0x11, 0x1B, 0x15, 0x15, 0x11, 0x11, 0x11 }; return g; }
    case 'N': { static const uint8_t g[7] = { 0x11, 0x19, 0x15, 0x13, 0x11, 0x11, 0x11 }; return g; }
    case 'O': { static const uint8_t g[7] = { 0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E }; return g; }
    case 'P': { static const uint8_t g[7] = { 0x1E, 0x11, 0x11, 0x1E, 0x10, 0x10, 0x10 }; return g; }
    case 'Q': { static const uint8_t g[7] = { 0x0E, 0x11, 0x11, 0x11, 0x15, 0x12, 0x0D }; return g; }
    case 'R': { static const uint8_t g[7] = { 0x1E, 0x11, 0x11, 0x1E, 0x14, 0x12, 0x11 }; return g; }
    case 'S': { static const uint8_t g[7] = { 0x0F, 0x10, 0x10, 0x0E, 0x01, 0x01, 0x1E }; return g; }
    case 'T': { static const uint8_t g[7] = { 0x1F, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04 }; return g; }
    case 'U': { static const uint8_t g[7] = { 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E }; return g; }
    case 'V': { static const uint8_t g[7] = { 0x11, 0x11, 0x11, 0x11, 0x11, 0x0A, 0x04 }; return g; }
    case 'W': { static const uint8_t g[7] = { 0x11, 0x11, 0x11, 0x15, 0x15, 0x1B, 0x11 }; return g; }
    case 'X': { static const uint8_t g[7] = { 0x11, 0x11, 0x0A, 0x04, 0x0A, 0x11, 0x11 }; return g; }
    case 'Y': { static const uint8_t g[7] = { 0x11, 0x11, 0x0A, 0x04, 0x04, 0x04, 0x04 }; return g; }
    case 'Z': { static const uint8_t g[7] = { 0x1F, 0x01, 0x02, 0x04, 0x08, 0x10, 0x1F }; return g; }
    case '!': { static const uint8_t g[7] = { 0x04, 0x04, 0x04, 0x04, 0x04, 0x00, 0x04 }; return g; }
    case '%': { static const uint8_t g[7] = { 0x19, 0x19, 0x02, 0x04, 0x08, 0x13, 0x13 }; return g; }
    case '(': { static const uint8_t g[7] = { 0x02, 0x04, 0x08, 0x08, 0x08, 0x04, 0x02 }; return g; }
    case ')': { static const uint8_t g[7] = { 0x08, 0x04, 0x02, 0x02, 0x02, 0x04, 0x08 }; return g; }
    case '*': { static const uint8_t g[7] = { 0x00, 0x15, 0x0E, 0x1F, 0x0E, 0x15, 0x00 }; return g; }
    case '+': { static const uint8_t g[7] = { 0x00, 0x04, 0x04, 0x1F, 0x04, 0x04, 0x00 }; return g; }
    case ',': { static const uint8_t g[7] = { 0x00, 0x00, 0x00, 0x00, 0x04, 0x04, 0x08 }; return g; }
    case '-': { static const uint8_t g[7] = { 0x00, 0x00, 0x00, 0x1F, 0x00, 0x00, 0x00 }; return g; }
    case '.': { static const uint8_t g[7] = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x0C, 0x0C }; return g; }
    case '/': { static const uint8_t g[7] = { 0x01, 0x02, 0x04, 0x08, 0x10, 0x00, 0x00 }; return g; }
    case ':': { static const uint8_t g[7] = { 0x00, 0x0C, 0x0C, 0x00, 0x0C, 0x0C, 0x00 }; return g; }
    case '<': { static const uint8_t g[7] = { 0x02, 0x04, 0x08, 0x10, 0x08, 0x04, 0x02 }; return g; }
    case '>': { static const uint8_t g[7] = { 0x08, 0x04, 0x02, 0x01, 0x02, 0x04, 0x08 }; return g; }
    case '^': { static const uint8_t g[7] = { 0x04, 0x0A, 0x11, 0x00, 0x00, 0x00, 0x00 }; return g; }
    case '|': { static const uint8_t g[7] = { 0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04 }; return g; }
    default: return GLYPH_BLANK;
    }
}

void DrawRetroChar(RetroCanvas c, int x, int y, char ch, uint32_t color, int scale) {
    const uint8_t* rows = RetroGlyph(ch);
    for (int r = 0; r < 7; ++r) {
        for (int col = 0; col < 5; ++col) {
            if (!((rows[r] >> (4 - col)) & 1)) continue;
            for (int dy = 0; dy < scale; ++dy) {
                for (int dx = 0; dx < scale; ++dx) PutPixel(c, x + col * scale + dx, y + r * scale + dy, color);
            }
        }
    }
}

void DrawRetroText(RetroCanvas c, int x, int y, const char* text, uint32_t color, int scale) {
    for (; *text; ++text, x += 6 * scale) DrawRetroChar(c, x, y, *text, color, scale);
}

void UpdateSparkles(std::vector<RetroSparkle>& sparkles) {
    for (size_t i = 0; i < sparkles.size(); ) {
        RetroSparkle& p = sparkles[i];
        p.x += p.vx;
        p.y += p.vy;
        if (++p.life >= p.maxLife) sparkles.erase(sparkles.begin() + static_cast<std::ptrdiff_t>(i));
        else ++i;
    }
}

void DrawSparkles(RetroCanvas c, const std::vector<RetroSparkle>& sparkles) {
    for (const RetroSparkle& p : sparkles) PutPixel(c, (int)p.x, (int)p.y, p.color);
}
