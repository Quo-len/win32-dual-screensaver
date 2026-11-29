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

void PresentAndFadePixels(HDC dc, int x, int y, uint32_t* pixels, int w, int h, uint8_t amount) {
    if (w <= 0 || h <= 0) return;

    size_t stride = 0;
    uint32_t* dstBase = BackBufferBlock(dc, x, y, w, h, stride);
    if (!dstBase) {
        PresentPixels(dc, x, y, pixels, w, h);
        FadePixels(pixels, static_cast<size_t>(w) * h, amount);
        return;
    }

    const __m128i subV = FadeMask(amount);
    const __m128i alphaV = _mm_set1_epi32(static_cast<int>(0xFF000000u));
    for (int row = 0; row < h; ++row) {
        uint32_t* src = pixels + static_cast<size_t>(row) * w;
        uint32_t* dst = dstBase + row * stride;
        int i = 0;
        for (; i + 4 <= w; i += 4) {
            __m128i v = _mm_loadu_si128(reinterpret_cast<const __m128i*>(src + i));
            _mm_storeu_si128(reinterpret_cast<__m128i*>(dst + i), v);
            v = _mm_or_si128(_mm_subs_epu8(v, subV), alphaV);
            _mm_storeu_si128(reinterpret_cast<__m128i*>(src + i), v);
        }
        for (; i < w; ++i) {
            dst[i] = src[i];
            src[i] = FadePixel(src[i], amount);
        }
    }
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
