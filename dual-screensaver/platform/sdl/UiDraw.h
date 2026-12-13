#pragma once
// Software painter for the SDL settings window: anti-aliased rounded rectangles, circles and
// lines, with coverage from signed distances as GDI+ anti-aliasing gives the Win32 window, and
// UI text from glyph atlases, laid out the way DrawText does. Everything draws into a Frame.
#include "Frame.h"
#include "Font.h"
#include "GlyphAtlas.h"
#include "PixelCanvas.h"
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace ui {

// Pixel rectangle [x0, x1) x [y0, y1).
struct Rect {
    int x0 = 0, y0 = 0, x1 = 0, y1 = 0;

    int W() const { return x1 - x0; }
    int H() const { return y1 - y0; }
    bool Empty() const { return x1 <= x0 || y1 <= y0; }
    bool Contains(int x, int y) const { return x >= x0 && x < x1 && y >= y0 && y < y1; }
};

Rect Intersect(const Rect& a, const Rect& b);

// Colors are 0xRRGGBB; alpha is 0..255.
class Painter {
public:
    void Begin(const Frame& f);

    // Clips drawing to `r` within the current clip until the matching PopClip.
    void PushClip(const Rect& r);
    void PopClip();
    const Rect& Clip() const { return clips.back(); }
    PixelCanvas& Canvas() { return canvas; }

    void FillRect(const Rect& r, uint32_t rgb, int alpha = 255);
    void FillRound(const Rect& r, float radius, uint32_t rgb, int alpha = 255);
    // Outline of width `width` drawn inside `r`.
    void StrokeRound(const Rect& r, float radius, uint32_t rgb, float width = 1.0f);
    void FillCircle(float cx, float cy, float radius, uint32_t rgb);
    // Ring of width `width` centered on the circle of `radius`.
    void StrokeCircle(float cx, float cy, float radius, uint32_t rgb, float width);
    // Connected line through `count` points (x, y pairs in `xy`) with round caps and joins.
    void Polyline(const float* xy, int count, float width, uint32_t rgb);

private:
    template <class Coverage>
    void Shade(const Rect& area, uint32_t rgb, int alpha, Coverage coverage);

    PixelCanvas canvas;
    std::vector<Rect> clips;
};

// TextFont::Draw flags, after DrawText's DT_ ones.
enum TextFlags : unsigned {
    kLeft = 0,
    kCenter = 1,
    kRight = 2,
    kVCenter = 4,   // single line centered vertically in the rect
    kEllipsis = 8,  // single line cut with "..." to fit the rect
    kWrap = 16,     // lines broken between words to fit the rect width
};

// One UI font: characters U+0020..U+00FF, anything else drawn as '?'.
class TextFont {
public:
    void Build(const FontSpec& spec);

    int Height() const { return metrics.height; }
    int Width(std::wstring_view s) const;
    // Height of `s` wrapped to `width`, as Draw with kWrap lays it out.
    int WrappedHeight(std::wstring_view s, int width) const;
    // Draws `s` in `r`, clipped to `r`.
    void Draw(Painter& p, std::wstring_view s, const Rect& r, uint32_t rgb, unsigned flags) const;

private:
    static constexpr wchar_t kFirst = 32;
    static constexpr int kCount = 224;

    int Glyph(wchar_t c) const;
    std::vector<std::wstring> Lines(std::wstring_view s, int width) const;
    void DrawLine(Painter& p, std::wstring_view s, int x, int y, uint32_t rgb, const Rect& clip) const;

    GlyphAtlas atlas;
    FontMetrics metrics;
};

} // namespace ui
