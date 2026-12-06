#pragma once
#include "PixelCanvas.h"
#include "Font.h"
#include <string_view>
#include <vector>
#include <cstdint>

// Glyphs of one font pre-rendered once, then stamped into a PixelCanvas
// in any color. Replaces per-character TextOut/SetTextColor calls, which are slow.
class GlyphAtlas {
public:
    // Renders glyphs [first, first + count) of the font.
    void Build(const FontSpec& font, wchar_t first, int count);

    // Draws glyph `index` as TextOut would with its origin at (x, y), in color 0xRRGGBB,
    // over a black background. Overlapping glyphs keep the brighter value per channel.
    void Draw(PixelCanvas& canvas, int x, int y, int index, uint32_t rgb) const;

    // Draws the characters of `text` left to right from (x, y) like TextOut over black, each
    // moved on by its advance width. Characters outside the atlas are skipped. Returns the end x.
    int DrawString(PixelCanvas& canvas, int x, int y, std::string_view text, uint32_t rgb) const;

    // Advance width of glyph `index`.
    int Advance(int index) const { return index >= 0 && index < glyphCount ? advances[index] : 0; }

    // Alpha-blends glyph `index` over arbitrary existing background pixels in `canvas`.
    void DrawBlend(PixelCanvas& canvas, int x, int y, int index, uint32_t rgb) const;

    // Alpha-blends glyph `index` clipped to [clipX0, clipX1) x [clipY0, clipY1).
    void DrawBlendClipped(PixelCanvas& canvas, int x, int y, int index, uint32_t rgb,
                          int clipX0, int clipY0, int clipX1, int clipY1) const;

private:
    // Smallest cell-relative rectangle holding all of a glyph's non-black pixels.
    struct Bounds { int x0, y0, x1, y1; };

    std::vector<uint32_t> coverage;
    std::vector<Bounds> bounds;
    std::vector<int> advances;
    int glyphCount = 0;
    int firstChar = 0;
    int cellW = 0;
    int cellH = 0;
    int pad = 0;
};

// Origin of a cols x rows character block centered in `rect`, matching the layout
// DrawText(DT_CENTER) produced for rows joined with '\n'. Measured once per size.
struct CenteredTextBlock {
    int x = 0;
    int y = 0;

    void Update(const FontSpec& font, const IRect& rect, int cols, int rows);

private:
    FontSpec spec;
    int cols = -1, rows = -1, rectW = -1, rectH = -1;
};
