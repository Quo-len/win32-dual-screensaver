#include "Overlay.h"
#include "PixelCanvas.h"
#include "ScreenData.h"
#include "Simd.h"
#include <algorithm>
#include <initializer_list>

void FillRectPremul(const Frame& f, int x0, int y0, int x1, int y1, uint32_t col) {
    const IRect r = IntersectRects({ x0, y0, x1, y1 }, f.Bounds());
    for (int y = r.top; y < r.bottom; ++y) {
        uint32_t* row = f.Row(y);
        for (int x = r.left; x < r.right; ++x) {
            BlendPremul(row[x], col);
        }
    }
}

namespace {

// Glow: alpha is the brightest channel. Solid: any color is opaque.
template <OverlayKey Key>
uint32_t KeyPixel(uint32_t p) {
    const uint32_t rgb = p & 0x00FFFFFFu;
    uint32_t a = 0;
    if constexpr (Key == OverlayKey::Solid) {
        a = rgb != 0 ? 255u : 0u;
    } else {
        a = (std::max)((std::max)(rgb >> 16, (rgb >> 8) & 0xFF), rgb & 0xFF);
    }
    return (a << 24) | rgb;
}

template <OverlayKey Key>
void KeyRow(uint32_t* row, int x0, int x1) {
    int x = x0;
#if DS_HAVE_SSE2
    const __m128i rgbMask = _mm_set1_epi32(0x00FFFFFF);
    const __m128i zero = _mm_setzero_si128();
    for (; x + 4 <= x1; x += 4) {
        __m128i* p = reinterpret_cast<__m128i*>(row + x);
        const __m128i px = _mm_loadu_si128(p);
        // A cleared frame is mostly transparent black, which keys to itself.
        if (_mm_movemask_epi8(_mm_cmpeq_epi32(px, zero)) == 0xFFFF) continue;
        const __m128i rgb = _mm_and_si128(px, rgbMask);
        __m128i alpha;
        if constexpr (Key == OverlayKey::Solid) {
            alpha = _mm_andnot_si128(_mm_cmpeq_epi32(rgb, zero), _mm_set1_epi32(static_cast<int>(0xFF000000u)));
        } else {
            const __m128i m = _mm_max_epu8(_mm_max_epu8(rgb, _mm_srli_epi32(rgb, 8)), _mm_srli_epi32(rgb, 16));
            alpha = _mm_slli_epi32(m, 24);
        }
        _mm_storeu_si128(p, _mm_or_si128(rgb, alpha));
    }
#endif
    for (; x < x1; ++x) row[x] = KeyPixel<Key>(row[x]);
}

template <OverlayKey Key>
void KeyRect(const Frame& f, const IRect& c) {
    for (int y = c.top; y < c.bottom; ++y) KeyRow<Key>(f.Row(y), c.left, c.right);
}

} // namespace

void KeyOutBlack(const Frame& f, const IRect& r, OverlayKey key) {
    const IRect c = IntersectRects(r, f.Bounds());
    if (key == OverlayKey::Solid) KeyRect<OverlayKey::Solid>(f, c);
    else KeyRect<OverlayKey::Glow>(f, c);
}

// Adds `box` to the disjoint set, absorbing every rectangle it overlaps.
void OverlayDamage::Merge(IRect box) {
    for (size_t i = 0; i < rects.size();) {
        if (IntersectRects(rects[i], box).Empty()) {
            ++i;
            continue;
        }
        box = UnionRects(box, rects[i]);
        rects[i] = rects.back();
        rects.pop_back();
        i = 0;
    }
    rects.push_back(box);
}

void OverlayDamage::Begin(const Frame& f, ScreenData& data) {
    const bool full = data.fullRedraw || !started;
    started = true;
    rects.clear();
    if (full) {
        rects.push_back(f.Bounds());
    } else {
        for (const std::vector<IRect>* list : { &previous, &current }) {
            for (const IRect& box : *list) {
                const IRect clipped = IntersectRects(box, f.Bounds());
                if (!clipped.Empty()) Merge(clipped);
            }
        }
        data.MarkClean();
        for (const IRect& r : rects) data.MarkDirty(r);
    }
    for (const IRect& r : rects) ClearFrame(f, r);
    previous.swap(current);
    current.clear();
}
