// Windows backend of Font.h and GlyphAtlas::Build: fonts are made with CreateFont and glyphs
// rendered with TextOut, so text looks exactly as GDI draws it.
#include "FontGdi.h"
#include "GlyphAtlas.h"
#include <algorithm>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

HFONT CreateGdiFont(const FontSpec& spec) {
    static constexpr BYTE QUALITY[] = { DEFAULT_QUALITY, ANTIALIASED_QUALITY, CLEARTYPE_QUALITY };
    static constexpr BYTE FAMILY[] = { FIXED_PITCH | FF_MODERN, DEFAULT_PITCH | FF_SWISS };
    static constexpr BYTE CHARSET[] = { DEFAULT_CHARSET, ANSI_CHARSET, SHIFTJIS_CHARSET };
    return CreateFontA(spec.height, 0, 0, 0, spec.weight, FALSE, FALSE, FALSE,
        CHARSET[static_cast<int>(spec.charset)], OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        QUALITY[static_cast<int>(spec.quality)], FAMILY[static_cast<int>(spec.family)], spec.face);
}

bool GdiCellSize(HDC dc, HFONT font, int& cellW, int& cellH) {
    if (!font) return false;
    TEXTMETRICW tm;
    const HGDIOBJ old = SelectObject(dc, font);
    const bool ok = GetTextMetricsW(dc, &tm) && tm.tmAveCharWidth > 0 && tm.tmHeight > 0;
    SelectObject(dc, old);
    if (!ok) return false;
    cellW = tm.tmAveCharWidth;
    cellH = tm.tmHeight;
    return true;
}

namespace {

// A memory DC with the font selected, released on scope exit.
struct FontDC {
    HDC dc;
    HFONT font;
    HGDIOBJ old;
    explicit FontDC(const FontSpec& spec) : dc(CreateCompatibleDC(NULL)), font(CreateGdiFont(spec)), old(SelectObject(dc, font)) {}
    ~FontDC() {
        SelectObject(dc, old);
        DeleteObject(font);
        DeleteDC(dc);
    }
};

} // namespace

FontMetrics MeasureFont(const FontSpec& spec) {
    thread_local std::vector<std::pair<FontSpec, FontMetrics>> cache;
    for (const auto& entry : cache) {
        if (entry.first == spec) return entry.second;
    }

    FontMetrics m;
    {
        FontDC f(spec);
        TEXTMETRICW tm;
        if (GetTextMetricsW(f.dc, &tm)) {
            m.charWidth = tm.tmAveCharWidth;
            m.height = tm.tmHeight;
            m.ascent = tm.tmAscent;
            m.internalLeading = tm.tmInternalLeading;
        }
    }
    if (cache.size() >= 32) cache.clear();
    cache.emplace_back(spec, m);
    return m;
}

void MeasureText(const FontSpec& spec, const std::string& text, int& w, int& h) {
    FontDC f(spec);
    RECT calc = { 0, 0, 0, 0 };
    DrawTextA(f.dc, text.c_str(), -1, &calc, DT_CALCRECT | DT_LEFT | DT_NOPREFIX);
    w = calc.right - calc.left;
    h = calc.bottom - calc.top;
}

void MeasureTextBlock(const FontSpec& spec, int cols, int rows, int& w, int& h) {
    std::string block;
    block.reserve(static_cast<size_t>(cols + 1) * rows);
    for (int row = 0; row < rows; ++row) {
        block.append(cols, ' ');
        block += '\n';
    }
    FontDC f(spec);
    RECT calc = { 0, 0, 0, 0 };
    DrawTextA(f.dc, block.c_str(), -1, &calc, DT_CALCRECT | DT_CENTER);
    SIZE line = {};
    GetTextExtentPoint32A(f.dc, block.c_str(), cols, &line);
    w = line.cx;
    h = calc.bottom - calc.top;
}

void GlyphAtlas::Build(const FontSpec& spec, wchar_t first, int count) {
    HFONT font = CreateGdiFont(spec);
    HDC dc = CreateCompatibleDC(NULL);
    HGDIOBJ oldFont = SelectObject(dc, font);

    TEXTMETRICW tm;
    GetTextMetricsW(dc, &tm);
    int maxW = 0;
    advances.assign(count, 0);
    for (int g = 0; g < count; ++g) {
        wchar_t ch = static_cast<wchar_t>(first + g);
        SIZE sz;
        if (GetTextExtentPoint32W(dc, &ch, 1, &sz)) {
            advances[g] = sz.cx;
            if (sz.cx > maxW) maxW = sz.cx;
        }
    }
    firstChar = first;

    pad = tm.tmHeight / 4 + 1;
    cellW = maxW + tm.tmOverhang + pad * 2;
    cellH = tm.tmHeight + pad * 2;
    glyphCount = count;
    int atlasW = cellW * count;

    BITMAPINFO bmi = {};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = atlasW;
    bmi.bmiHeader.biHeight = -cellH;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    void* bits = nullptr;
    HBITMAP dib = CreateDIBSection(dc, &bmi, DIB_RGB_COLORS, &bits, NULL, 0);
    if (!dib || !bits) {
        if (dib) DeleteObject(dib);
        SelectObject(dc, oldFont);
        DeleteDC(dc);
        DeleteObject(font);
        glyphCount = 0;
        coverage.clear();
        bounds.clear();
        return;
    }
    HGDIOBJ oldBmp = SelectObject(dc, dib);

    RECT r = { 0, 0, atlasW, cellH };
    FillRect(dc, &r, (HBRUSH)GetStockObject(BLACK_BRUSH));
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, RGB(255, 255, 255));
    for (int g = 0; g < count; ++g) {
        wchar_t ch = static_cast<wchar_t>(first + g);
        TextOutW(dc, g * cellW + pad, pad, &ch, 1);
    }
    GdiFlush();

    const uint32_t* px = static_cast<const uint32_t*>(bits);
    const size_t tilePixels = static_cast<size_t>(cellW) * cellH;
    coverage.resize(static_cast<size_t>(count) * tilePixels);
    for (int g = 0; g < count; ++g) {
        uint32_t* dstTile = coverage.data() + static_cast<size_t>(g) * tilePixels;
        for (int y = 0; y < cellH; ++y) {
            const uint32_t* srcRow = px + static_cast<size_t>(y) * atlasW + g * cellW;
            std::memcpy(dstTile + static_cast<size_t>(y) * cellW, srcRow, static_cast<size_t>(cellW) * sizeof(uint32_t));
        }
    }

    bounds.assign(count, Bounds{ 0, 0, 0, 0 });
    for (int g = 0; g < count; ++g) {
        Bounds b = { cellW, cellH, 0, 0 };
        const uint32_t* tile = coverage.data() + static_cast<size_t>(g) * tilePixels;
        for (int y = 0; y < cellH; ++y) {
            const uint32_t* row = tile + static_cast<size_t>(y) * cellW;
            for (int x = 0; x < cellW; ++x) {
                if ((row[x] & 0x00FFFFFF) == 0) continue;
                b.x0 = (std::min)(b.x0, x);
                b.y0 = (std::min)(b.y0, y);
                b.x1 = (std::max)(b.x1, x + 1);
                b.y1 = (std::max)(b.y1, y + 1);
            }
        }
        if (b.x0 < b.x1) bounds[g] = b;
    }

    SelectObject(dc, oldBmp);
    SelectObject(dc, oldFont);
    DeleteObject(dib);
    DeleteDC(dc);
    DeleteObject(font);
}

