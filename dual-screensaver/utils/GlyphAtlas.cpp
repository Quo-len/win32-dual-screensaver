#include "GlyphAtlas.h"
#include <string>
#include <cstring>
#include <algorithm>
#include <emmintrin.h>

void GlyphAtlas::Build(HDC refDC, HFONT font, wchar_t first, int count) {
    HDC dc = CreateCompatibleDC(refDC);
    HGDIOBJ oldFont = SelectObject(dc, font);

    TEXTMETRICW tm;
    GetTextMetricsW(dc, &tm);
    int maxW = 0;
    for (int g = 0; g < count; ++g) {
        wchar_t ch = static_cast<wchar_t>(first + g);
        SIZE sz;
        if (GetTextExtentPoint32W(dc, &ch, 1, &sz) && sz.cx > maxW) maxW = sz.cx;
    }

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
}

void GlyphAtlas::Draw(PixelCanvas& canvas, int x, int y, int index, uint32_t rgb) const {
    if (index < 0 || index >= glyphCount) return;

    const uint32_t cr = (rgb >> 16) & 0xFF;
    const uint32_t cg = (rgb >> 8) & 0xFF;
    const uint32_t cb = rgb & 0xFF;

    const Bounds& box = bounds[index];
    const int originX = x - pad;
    const int originY = y - pad;
    const int sx0 = (std::max)(box.x0, -originX);
    const int sy0 = (std::max)(box.y0, -originY);
    const int sx1 = (std::min)(box.x1, canvas.Width() - originX);
    const int sy1 = (std::min)(box.y1, canvas.Height() - originY);
    if (sx0 >= sx1 || sy0 >= sy1) return;
    const int stride = cellW;
    const uint32_t* glyph = coverage.data() + static_cast<size_t>(index) * cellW * cellH;

    // Per-channel (coverage * color + 127) / 255, four pixels at a time. For u = v + 127
    // (at most 255 * 255 + 127), u / 255 == (u + 1 + (u >> 8)) >> 8 exactly.
    const __m128i zero = _mm_setzero_si128();
    const __m128i colorV = _mm_set_epi16(0, static_cast<short>(cr), static_cast<short>(cg), static_cast<short>(cb),
                                         0, static_cast<short>(cr), static_cast<short>(cg), static_cast<short>(cb));
    const __m128i bias = _mm_set1_epi16(127);
    const __m128i one = _mm_set1_epi16(1);
    const __m128i rgbMask = _mm_set1_epi32(0x00FFFFFF);
    auto scale = [&](__m128i cov16) {
        __m128i u = _mm_add_epi16(_mm_mullo_epi16(cov16, colorV), bias);
        return _mm_srli_epi16(_mm_add_epi16(_mm_add_epi16(u, one), _mm_srli_epi16(u, 8)), 8);
    };

    for (int sy = sy0; sy < sy1; ++sy) {
        const uint32_t* src = glyph + static_cast<size_t>(sy) * stride;
        uint32_t* dst = canvas.Row(originY + sy) + originX;
        int sx = sx0;
        for (; sx + 4 <= sx1; sx += 4) {
            const __m128i cov = _mm_loadu_si128(reinterpret_cast<const __m128i*>(src + sx));
            const __m128i lit = _mm_packus_epi16(scale(_mm_unpacklo_epi8(cov, zero)), scale(_mm_unpackhi_epi8(cov, zero)));
            const __m128i d = _mm_loadu_si128(reinterpret_cast<const __m128i*>(dst + sx));
            _mm_storeu_si128(reinterpret_cast<__m128i*>(dst + sx), _mm_and_si128(_mm_max_epu8(lit, d), rgbMask));
        }
        for (; sx < sx1; ++sx) {
            const uint32_t cov = src[sx];
            if ((cov & 0x00FFFFFF) == 0) continue;
            uint32_t r = (((cov >> 16) & 0xFF) * cr + 127) / 255;
            uint32_t g = (((cov >> 8) & 0xFF) * cg + 127) / 255;
            uint32_t b = ((cov & 0xFF) * cb + 127) / 255;
            const uint32_t d = dst[sx];
            r = (std::max)(r, (d >> 16) & 0xFF);
            g = (std::max)(g, (d >> 8) & 0xFF);
            b = (std::max)(b, d & 0xFF);
            dst[sx] = (r << 16) | (g << 8) | b;
        }
    }
}

void GlyphAtlas::DrawBlend(PixelCanvas& canvas, int x, int y, int index, uint32_t rgb) const {
    DrawBlendClipped(canvas, x, y, index, rgb, 0, 0, canvas.Width(), canvas.Height());
}

void GlyphAtlas::DrawBlendClipped(PixelCanvas& canvas, int x, int y, int index, uint32_t rgb,
                                  int clipX0, int clipY0, int clipX1, int clipY1) const {
    if (index < 0 || index >= glyphCount) return;

    const uint32_t cr = (rgb >> 16) & 0xFF;
    const uint32_t cg = (rgb >> 8) & 0xFF;
    const uint32_t cb = rgb & 0xFF;

    const Bounds& box = bounds[index];
    const int originX = x - pad;
    const int originY = y - pad;
    const int cx0 = (std::max)(0, clipX0);
    const int cy0 = (std::max)(0, clipY0);
    const int cx1 = (std::min)(canvas.Width(), clipX1);
    const int cy1 = (std::min)(canvas.Height(), clipY1);
    const int sx0 = (std::max)(box.x0, cx0 - originX);
    const int sy0 = (std::max)(box.y0, cy0 - originY);
    const int sx1 = (std::min)(box.x1, cx1 - originX);
    const int sy1 = (std::min)(box.y1, cy1 - originY);
    if (sx0 >= sx1 || sy0 >= sy1) return;
    const int stride = cellW;
    const uint32_t* glyph = coverage.data() + static_cast<size_t>(index) * cellW * cellH;

    const __m128i zero = _mm_setzero_si128();
    const __m128i colorV = _mm_set_epi16(0, static_cast<short>(cr), static_cast<short>(cg), static_cast<short>(cb),
                                         0, static_cast<short>(cr), static_cast<short>(cg), static_cast<short>(cb));
    const __m128i max255 = _mm_set1_epi16(255);
    const __m128i bias = _mm_set1_epi16(127);
    const __m128i one = _mm_set1_epi16(1);
    const __m128i alphaMask = _mm_set1_epi32(static_cast<int>(0xFF000000u));
    auto blendHalf = [&](__m128i cov16, __m128i dst16) {
        __m128i inv = _mm_sub_epi16(max255, cov16);
        __m128i num = _mm_add_epi16(_mm_mullo_epi16(cov16, colorV), _mm_mullo_epi16(inv, dst16));
        __m128i u = _mm_add_epi16(num, bias);
        return _mm_srli_epi16(_mm_add_epi16(_mm_add_epi16(u, one), _mm_srli_epi16(u, 8)), 8);
    };

    for (int sy = sy0; sy < sy1; ++sy) {
        const uint32_t* src = glyph + static_cast<size_t>(sy) * stride;
        uint32_t* dst = canvas.Row(originY + sy) + originX;
        int sx = sx0;
        for (; sx + 4 <= sx1; sx += 4) {
            const __m128i cov = _mm_loadu_si128(reinterpret_cast<const __m128i*>(src + sx));
            const __m128i d = _mm_loadu_si128(reinterpret_cast<const __m128i*>(dst + sx));
            const __m128i lo = blendHalf(_mm_unpacklo_epi8(cov, zero), _mm_unpacklo_epi8(d, zero));
            const __m128i hi = blendHalf(_mm_unpackhi_epi8(cov, zero), _mm_unpackhi_epi8(d, zero));
            _mm_storeu_si128(reinterpret_cast<__m128i*>(dst + sx), _mm_or_si128(_mm_packus_epi16(lo, hi), alphaMask));
        }
        for (; sx < sx1; ++sx) {
            const uint32_t cov = src[sx];
            if ((cov & 0x00FFFFFF) == 0) continue;
            const uint32_t covR = (cov >> 16) & 0xFF;
            const uint32_t covG = (cov >> 8) & 0xFF;
            const uint32_t covB = cov & 0xFF;
            const uint32_t d = dst[sx];
            const uint32_t dr = (d >> 16) & 0xFF;
            const uint32_t dg = (d >> 8) & 0xFF;
            const uint32_t db = d & 0xFF;
            const uint32_t r = (covR * cr + (255 - covR) * dr + 127) / 255;
            const uint32_t g = (covG * cg + (255 - covG) * dg + 127) / 255;
            const uint32_t b = (covB * cb + (255 - covB) * db + 127) / 255;
            dst[sx] = 0xFF000000u | (r << 16) | (g << 8) | b;
        }
    }
}

void CenteredTextBlock::Update(HDC dc, const RECT& rect, int newCols, int newRows) {
    int newRectW = rect.right - rect.left;
    int newRectH = rect.bottom - rect.top;
    if (newCols == cols && newRows == rows && newRectW == rectW && newRectH == rectH) return;

    std::string block;
    block.reserve(static_cast<size_t>(newCols + 1) * newRows);
    for (int row = 0; row < newRows; ++row) {
        block.append(newCols, ' ');
        block += '\n';
    }
    RECT calcRect = rect;
    DrawTextA(dc, block.c_str(), -1, &calcRect, DT_CALCRECT | DT_CENTER);
    SIZE lineSize = {};
    GetTextExtentPoint32A(dc, block.c_str(), newCols, &lineSize);

    x = (rect.left + rect.right - lineSize.cx) / 2;
    y = (rect.bottom - (calcRect.bottom - calcRect.top)) / 2;
    cols = newCols;
    rows = newRows;
    rectW = newRectW;
    rectH = newRectH;
}
