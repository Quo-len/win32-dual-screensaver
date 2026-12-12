#include "PixelCanvas.h"
#include <algorithm>
#include <cstring>
#include "Simd.h"

// Destination of a w x h block at (x, y), or nullptr when the frame does not fully contain it.
static uint32_t* FrameBlock(const Frame& f, int x, int y, int w, int h) {
    if (!f.px || x < 0 || y < 0 || x + w > f.width || y + h > f.height) return nullptr;
    return f.Row(y) + x;
}

void PresentPixels(const Frame& f, int x, int y, const uint32_t* pixels, int w, int h) {
    if (w <= 0 || h <= 0) return;
    uint32_t* dst = FrameBlock(f, x, y, w, h);
    if (!dst) return;
    const size_t stride = static_cast<size_t>(f.stride);
    if (stride == static_cast<size_t>(w)) {
        std::memcpy(dst, pixels, static_cast<size_t>(w) * h * sizeof(uint32_t));
        return;
    }
    for (int row = 0; row < h; ++row) {
        std::memcpy(dst + row * stride, pixels + static_cast<size_t>(row) * w, static_cast<size_t>(w) * sizeof(uint32_t));
    }
}

void ClearFrame(const Frame& f, const IRect& r) {
    const IRect c = IntersectRects(r, f.Bounds());
    if (c.Empty()) return;
    if (c.left == 0 && c.right == f.width && f.stride == f.width) {
        std::memset(f.Row(c.top), 0, static_cast<size_t>(f.width) * (c.bottom - c.top) * sizeof(uint32_t));
        return;
    }
    for (int y = c.top; y < c.bottom; ++y) {
        std::memset(f.Row(y) + c.left, 0, static_cast<size_t>(c.right - c.left) * sizeof(uint32_t));
    }
}

void PresentScaledPixels(const Frame& f, int dstX, int dstY, int dstW, int dstH, const uint32_t* src, int srcW, int srcH) {
    if (!src || dstW <= 0 || dstH <= 0 || srcW <= 0 || srcH <= 0) return;
    if (srcW == dstW && srcH == dstH) {
        PresentPixels(f, dstX, dstY, src, srcW, srcH);
        return;
    }

    uint32_t* dstBase = FrameBlock(f, dstX, dstY, dstW, dstH);
    if (!dstBase) return;
    const size_t stride = static_cast<size_t>(f.stride);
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

#if DS_HAVE_SSE2
static inline __m128i FadeMask(uint8_t amount) {
    const uint32_t sub = (static_cast<uint32_t>(amount) << 16) | (static_cast<uint32_t>(amount) << 8) | amount;
    return _mm_set1_epi32(static_cast<int>(sub));
}
#endif

void FadePixels(uint32_t* pixels, size_t count, uint8_t amount) {
    size_t i = 0;
#if DS_HAVE_SSE2
    const __m128i subV = FadeMask(amount);
    const __m128i alphaV = _mm_set1_epi32(static_cast<int>(0xFF000000u));
    for (; i + 4 <= count; i += 4) {
        __m128i v = _mm_loadu_si128(reinterpret_cast<const __m128i*>(pixels + i));
        v = _mm_or_si128(_mm_subs_epu8(v, subV), alphaV);
        _mm_storeu_si128(reinterpret_cast<__m128i*>(pixels + i), v);
    }
#endif
    for (; i < count; ++i) pixels[i] = FadePixel(pixels[i], amount);
}

// Copies n pixels from src to dst, then fades src in place.
static void CopyAndFadeSpan(uint32_t* src, uint32_t* dst, int n, uint8_t amount) {
    int i = 0;
#if DS_HAVE_SSE2
    const __m128i subV = FadeMask(amount);
    const __m128i alphaV = _mm_set1_epi32(static_cast<int>(0xFF000000u));
    for (; i + 4 <= n; i += 4) {
        __m128i v = _mm_loadu_si128(reinterpret_cast<const __m128i*>(src + i));
        _mm_storeu_si128(reinterpret_cast<__m128i*>(dst + i), v);
        v = _mm_or_si128(_mm_subs_epu8(v, subV), alphaV);
        _mm_storeu_si128(reinterpret_cast<__m128i*>(src + i), v);
    }
#endif
    for (; i < n; ++i) {
        dst[i] = src[i];
        src[i] = FadePixel(src[i], amount);
    }
}

void PresentAndFadePixels(const Frame& f, int x, int y, uint32_t* pixels, int w, int h, uint8_t amount) {
    if (w <= 0 || h <= 0) return;

    uint32_t* dstBase = FrameBlock(f, x, y, w, h);
    if (!dstBase) return;
    const size_t stride = static_cast<size_t>(f.stride);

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

IRect TrailBuffer::PresentAndFade(const Frame& f, int x, int y, bool all) {
    IRect shown;
    if (width <= 0 || height <= 0) return shown;

    uint32_t* dstBase = FrameBlock(f, x, y, width, height);
    if (!dstBase) return shown;
    const size_t stride = static_cast<size_t>(f.stride);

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
                CopyAndFadeSpan(src, dstBase + row * stride + x0, n, fade);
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

void PixelCanvas::Begin(const Frame& f, int x, int y, int w, int h) {
    width = w;
    height = h;
    base = FrameBlock(f, x, y, w, h);
    stride = static_cast<size_t>(f.stride);
    if (!base) width = height = 0;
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
#if DS_HAVE_SSE2
    const __m128i colV = _mm_set1_epi32(static_cast<int>(col));
#endif
    for (int row = y0; row < y1; ++row) {
        uint32_t* dst = base + static_cast<size_t>(row) * stride;
        int colIdx = x0;
#if DS_HAVE_SSE2
        for (; colIdx + 4 <= x1; colIdx += 4) {
            _mm_storeu_si128(reinterpret_cast<__m128i*>(dst + colIdx), colV);
        }
#endif
        for (; colIdx < x1; ++colIdx) dst[colIdx] = col;
    }
}
