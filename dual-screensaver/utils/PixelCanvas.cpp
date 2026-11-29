#include "PixelCanvas.h"
#include <algorithm>
#include <cstring>
#include <emmintrin.h>

// GetObject reports every DIB section as bottom-up, so the top-down ones made by
// CreateBackBuffer are remembered by handle.
static std::vector<HBITMAP> s_backBuffers;

HBITMAP CreateBackBuffer(HDC refDC, int w, int h) {
    BITMAPINFO bmi = {};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = w;
    bmi.bmiHeader.biHeight = -h;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HBITMAP bmp = CreateDIBSection(refDC, &bmi, DIB_RGB_COLORS, &bits, NULL, 0);
    if (!bmp) return CreateCompatibleBitmap(refDC, w, h);
    s_backBuffers.push_back(bmp);
    return bmp;
}

void DeleteBackBuffer(HBITMAP bmp) {
    if (!bmp) return;
    s_backBuffers.erase(std::remove(s_backBuffers.begin(), s_backBuffers.end(), bmp), s_backBuffers.end());
    DeleteObject(bmp);
}

uint32_t* GetBackBufferPixels(HDC dc, int& w, int& h) {
    HGDIOBJ bmp = GetCurrentObject(dc, OBJ_BITMAP);
    if (!bmp || std::find(s_backBuffers.begin(), s_backBuffers.end(), bmp) == s_backBuffers.end()) return nullptr;
    DIBSECTION ds;
    if (GetObject(bmp, sizeof(ds), &ds) != sizeof(ds) || !ds.dsBm.bmBits) return nullptr;
    GdiFlush();
    w = ds.dsBm.bmWidth;
    h = ds.dsBm.bmHeight;
    return static_cast<uint32_t*>(ds.dsBm.bmBits);
}

// Destination rows for a w x h block at (x, y) when `dc` is a back buffer that fully contains it.
static uint32_t* BackBufferBlock(HDC dc, int x, int y, int w, int h, size_t& stride) {
    int bw = 0, bh = 0;
    uint32_t* bits = GetBackBufferPixels(dc, bw, bh);
    if (!bits || x < 0 || y < 0 || x + w > bw || y + h > bh) return nullptr;
    stride = static_cast<size_t>(bw);
    return bits + static_cast<size_t>(y) * stride + x;
}

void PresentPixels(HDC dc, int x, int y, const uint32_t* pixels, int w, int h) {
    if (w <= 0 || h <= 0) return;

    size_t stride = 0;
    if (uint32_t* dst = BackBufferBlock(dc, x, y, w, h, stride)) {
        if (stride == static_cast<size_t>(w)) {
            std::memcpy(dst, pixels, static_cast<size_t>(w) * h * sizeof(uint32_t));
        }
        else {
            for (int row = 0; row < h; ++row) {
                std::memcpy(dst + row * stride, pixels + static_cast<size_t>(row) * w, static_cast<size_t>(w) * sizeof(uint32_t));
            }
        }
        return;
    }

    BITMAPINFO bmi = {};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = w;
    bmi.bmiHeader.biHeight = -h;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;
    SetDIBitsToDevice(dc, x, y, w, h, 0, 0, 0, h, pixels, &bmi, DIB_RGB_COLORS);
}

void ClearBackBuffer(HDC dc, const RECT& rect) {
    int bw = 0, bh = 0;
    uint32_t* bits = GetBackBufferPixels(dc, bw, bh);
    if (bits && rect.left == 0 && rect.top == 0 && rect.right == bw && rect.bottom == bh) {
        std::memset(bits, 0, static_cast<size_t>(bw) * bh * sizeof(uint32_t));
        return;
    }
    FillRect(dc, &rect, (HBRUSH)GetStockObject(BLACK_BRUSH));
}

void PresentScaledPixels(HDC dc, int dstX, int dstY, int dstW, int dstH, const uint32_t* src, int srcW, int srcH) {
    if (!src || dstW <= 0 || dstH <= 0 || srcW <= 0 || srcH <= 0) return;
    if (srcW == dstW && srcH == dstH) {
        PresentPixels(dc, dstX, dstY, src, srcW, srcH);
        return;
    }

    size_t stride = 0;
    uint32_t* dstBase = BackBufferBlock(dc, dstX, dstY, dstW, dstH, stride);
    if (!dstBase) {
        BITMAPINFO bmi = {};
        bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth = srcW;
        bmi.bmiHeader.biHeight = -srcH;
        bmi.bmiHeader.biPlanes = 1;
        bmi.bmiHeader.biBitCount = 32;
        bmi.bmiHeader.biCompression = BI_RGB;
        SetStretchBltMode(dc, COLORONCOLOR);
        StretchDIBits(dc, dstX, dstY, dstW, dstH, 0, 0, srcW, srcH, src, &bmi, DIB_RGB_COLORS, SRCCOPY);
        return;
    }

    thread_local std::vector<int> xMap;
    thread_local int cachedSrcW = 0;
    thread_local int cachedDstW = 0;
    if (srcW != cachedSrcW || dstW != cachedDstW) {
        xMap.resize(dstW);
        for (int x = 0; x < dstW; ++x) {
            xMap[x] = static_cast<int>((static_cast<int64_t>(x) * srcW) / dstW);
        }
        cachedSrcW = srcW;
        cachedDstW = dstW;
    }

    int prevSy = -1;
    const uint32_t* prevDstRow = nullptr;
    const int* xm = xMap.data();

    for (int dy = 0; dy < dstH; ++dy) {
        const int sy = static_cast<int>((static_cast<int64_t>(dy) * srcH) / dstH);
        uint32_t* dstRow = dstBase + static_cast<size_t>(dy) * stride;
        if (sy == prevSy) {
            std::memcpy(dstRow, prevDstRow, static_cast<size_t>(dstW) * sizeof(uint32_t));
            continue;
        }

        const uint32_t* srcRow = src + static_cast<size_t>(sy) * srcW;
        int x = 0;
        for (; x + 4 <= dstW; x += 4) {
            dstRow[x] = srcRow[xm[x]];
            dstRow[x + 1] = srcRow[xm[x + 1]];
            dstRow[x + 2] = srcRow[xm[x + 2]];
            dstRow[x + 3] = srcRow[xm[x + 3]];
        }
        for (; x < dstW; ++x) {
            dstRow[x] = srcRow[xm[x]];
        }
        prevSy = sy;
        prevDstRow = dstRow;
    }
}

static inline uint32_t FadePixel(uint32_t c, uint32_t amount) {
    uint32_t r = (c >> 16) & 0xFF, g = (c >> 8) & 0xFF, b = c & 0xFF;
    r = r > amount ? r - amount : 0;
    g = g > amount ? g - amount : 0;
    b = b > amount ? b - amount : 0;
    return 0xFF000000u | (r << 16) | (g << 8) | b;
}

static inline __m128i FadeMask(uint8_t amount) {
    const uint32_t sub = (static_cast<uint32_t>(amount) << 16) | (static_cast<uint32_t>(amount) << 8) | amount;
    return _mm_set1_epi32(static_cast<int>(sub));
}

void FadePixels(uint32_t* pixels, size_t count, uint8_t amount) {
    const __m128i subV = FadeMask(amount);
    const __m128i alphaV = _mm_set1_epi32(static_cast<int>(0xFF000000u));

    size_t i = 0;
    for (; i + 4 <= count; i += 4) {
        __m128i v = _mm_loadu_si128(reinterpret_cast<const __m128i*>(pixels + i));
        v = _mm_or_si128(_mm_subs_epu8(v, subV), alphaV);
        _mm_storeu_si128(reinterpret_cast<__m128i*>(pixels + i), v);
    }
    for (; i < count; ++i) pixels[i] = FadePixel(pixels[i], amount);
}

// Copies n pixels from src to dst, then fades src in place.
static void CopyAndFadeSpan(uint32_t* src, uint32_t* dst, int n, uint8_t amount) {
    const __m128i subV = FadeMask(amount);
    const __m128i alphaV = _mm_set1_epi32(static_cast<int>(0xFF000000u));
    int i = 0;
    for (; i + 4 <= n; i += 4) {
        __m128i v = _mm_loadu_si128(reinterpret_cast<const __m128i*>(src + i));
        _mm_storeu_si128(reinterpret_cast<__m128i*>(dst + i), v);
        v = _mm_or_si128(_mm_subs_epu8(v, subV), alphaV);
        _mm_storeu_si128(reinterpret_cast<__m128i*>(src + i), v);
    }
    for (; i < n; ++i) {
        dst[i] = src[i];
        src[i] = FadePixel(src[i], amount);
    }
}

void PresentAndFadePixels(HDC dc, int x, int y, uint32_t* pixels, int w, int h, uint8_t amount) {
    if (w <= 0 || h <= 0) return;

    size_t stride = 0;
    uint32_t* dstBase = BackBufferBlock(dc, x, y, w, h, stride);
    if (!dstBase) {
        PresentPixels(dc, x, y, pixels, w, h);
        FadePixels(pixels, static_cast<size_t>(w) * h, amount);
        return;
    }

    for (int row = 0; row < h; ++row) {
        CopyAndFadeSpan(pixels + static_cast<size_t>(row) * w, dstBase + row * stride, w, amount);
    }
}

bool TrailBuffer::Resize(int w, int h, uint8_t fadeAmount) {
    if (w == width && h == height && fadeAmount == fade && !pixels.empty()) return false;
    width = w;
    height = h;
    fade = fadeAmount > 0 ? fadeAmount : 1;
    // A pixel lit at full brightness needs ceil(255 / fade) fades to reach black, and is
    // presented once more after the last one.
    lifeFrames = static_cast<uint16_t>((255 + fade - 1) / fade + 1);
    tilesX = (w + (1 << TILE_SHIFT) - 1) >> TILE_SHIFT;
    tilesY = (h + (1 << TILE_SHIFT) - 1) >> TILE_SHIFT;
    pixels.assign(static_cast<size_t>(w) * h, 0xFF000000u);
    tileLife.assign(static_cast<size_t>(tilesX) * tilesY, 0);
    return true;
}

void TrailBuffer::Clear() {
    std::fill(pixels.begin(), pixels.end(), 0xFF000000u);
    for (uint16_t& life : tileLife) {
        if (life > 1) life = 1;
    }
}

void TrailBuffer::TouchRect(int x0, int y0, int x1, int y1) {
    x0 = (std::max)(x0, 0);
    y0 = (std::max)(y0, 0);
    x1 = (std::min)(x1, width - 1);
    y1 = (std::min)(y1, height - 1);
    if (x0 > x1 || y0 > y1) return;
    for (int ty = y0 >> TILE_SHIFT; ty <= (y1 >> TILE_SHIFT); ++ty) {
        uint16_t* row = tileLife.data() + static_cast<size_t>(ty) * tilesX;
        for (int tx = x0 >> TILE_SHIFT; tx <= (x1 >> TILE_SHIFT); ++tx) row[tx] = lifeFrames;
    }
}

RECT TrailBuffer::PresentAndFade(HDC dc, int x, int y, bool all) {
    RECT shown = { 0, 0, 0, 0 };
    if (width <= 0 || height <= 0) return shown;

    size_t stride = 0;
    uint32_t* dstBase = BackBufferBlock(dc, x, y, width, height, stride);
    if (!dstBase) {
        PresentPixels(dc, x, y, pixels.data(), width, height);
        all = true;
    }

    int minTx = tilesX, maxTx = -1, minTy = tilesY, maxTy = -1;
    for (int ty = 0; ty < tilesY; ++ty) {
        uint16_t* life = tileLife.data() + static_cast<size_t>(ty) * tilesX;
        const int y0 = ty << TILE_SHIFT;
        const int y1 = (std::min)(y0 + (1 << TILE_SHIFT), height);

        int tx = 0;
        while (tx < tilesX) {
            if (!all && life[tx] == 0) {
                ++tx;
                continue;
            }
            int runEnd = tx;
            while (runEnd < tilesX && (all || life[runEnd] != 0)) {
                if (life[runEnd] != 0) --life[runEnd];
                ++runEnd;
            }

            const int x0 = tx << TILE_SHIFT;
            const int n = (std::min)(runEnd << TILE_SHIFT, width) - x0;
            for (int row = y0; row < y1; ++row) {
                uint32_t* src = pixels.data() + static_cast<size_t>(row) * width + x0;
                if (dstBase) CopyAndFadeSpan(src, dstBase + row * stride + x0, n, fade);
                else FadePixels(src, static_cast<size_t>(n), fade);
            }

            minTx = (std::min)(minTx, tx);
            maxTx = (std::max)(maxTx, runEnd - 1);
            minTy = (std::min)(minTy, ty);
            maxTy = ty;
            tx = runEnd;
        }
    }

    if (maxTx < 0) return shown;
    shown.left = x + (minTx << TILE_SHIFT);
    shown.top = y + (minTy << TILE_SHIFT);
    shown.right = x + (std::min)((maxTx + 1) << TILE_SHIFT, width);
    shown.bottom = y + (std::min)((maxTy + 1) << TILE_SHIFT, height);
    return shown;
}

void PixelCanvas::Begin(HDC dc, int x, int y, int w, int h) {
    width = w;
    height = h;
    originX = x;
    originY = y;

    base = BackBufferBlock(dc, x, y, w, h, stride);
    direct = base != nullptr;
    if (direct) {
        pixels.clear();
        pixels.shrink_to_fit();
        return;
    }

    size_t size = static_cast<size_t>(w) * h;
    if (pixels.size() != size) pixels.assign(size, 0);
    else std::memset(pixels.data(), 0, size * sizeof(uint32_t));
    base = pixels.data();
    stride = static_cast<size_t>(w);
}

void PixelCanvas::End(HDC dc) const {
    if (!direct) PresentPixels(dc, originX, originY, pixels.data(), width, height);
}

void PixelCanvas::Clear(uint32_t rgb) {
    FillRect(0, 0, width, height, rgb);
}

void PixelCanvas::FillRect(int x, int y, int w, int h, uint32_t rgb) {
    int x0 = x < 0 ? 0 : x;
    int y0 = y < 0 ? 0 : y;
    int x1 = (x + w) > width ? width : (x + w);
    int y1 = (y + h) > height ? height : (y + h);
    if (x0 >= x1 || y0 >= y1) return;

    const uint32_t col = 0xFF000000u | (rgb & 0x00FFFFFFu);
    const __m128i colV = _mm_set1_epi32(static_cast<int>(col));
    for (int row = y0; row < y1; ++row) {
        uint32_t* dst = base + static_cast<size_t>(row) * stride;
        int colIdx = x0;
        for (; colIdx + 4 <= x1; colIdx += 4) {
            _mm_storeu_si128(reinterpret_cast<__m128i*>(dst + colIdx), colV);
        }
        for (; colIdx < x1; ++colIdx) dst[colIdx] = col;
    }
}
