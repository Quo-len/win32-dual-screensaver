#pragma once
#include "Frame.h"
#include <cstdint>
#include <vector>

// Drawing helpers for transparent savers. The window shows the desktop wherever alpha is 0,
// so every color here is premultiplied 0xAARRGGBB and drawn with source-over blending.

inline uint32_t PremulARGB(uint8_t a, uint8_t r, uint8_t g, uint8_t b) {
    const uint32_t pa = a;
    const uint32_t pr = (static_cast<uint32_t>(r) * pa + 127) / 255;
    const uint32_t pg = (static_cast<uint32_t>(g) * pa + 127) / 255;
    const uint32_t pb = (static_cast<uint32_t>(b) * pa + 127) / 255;
    return (pa << 24) | (pr << 16) | (pg << 8) | pb;
}

// Source-over blend of a premultiplied color onto a premultiplied pixel.
inline void BlendPremul(uint32_t& dst, uint32_t src) {
    const uint32_t sa = src >> 24;
    if (sa == 0) return;
    if (sa == 255 || dst == 0) {
        dst = src;
        return;
    }
    const uint32_t inv = 255 - sa;
    auto channel = [&](int shift) {
        const uint32_t s = (src >> shift) & 0xFF;
        const uint32_t d = (dst >> shift) & 0xFF;
        const uint32_t v = s + (d * inv + 127) / 255;
        return (v > 255 ? 255u : v) << shift;
    };
    dst = channel(24) | channel(16) | channel(8) | channel(0);
}

// Blends `col` over the pixels of [x0, x1) x [y0, y1) inside the frame.
void FillRectPremul(const Frame& f, int x0, int y0, int x1, int y1, uint32_t col);

// How KeyOutBlack turns an opaque saver's black background see-through.
enum class OverlayKey : uint8_t {
    Glow,  // alpha follows brightness: glowing text and flames fade into the desktop
    Solid, // every pixel that is not black stays opaque: solid shapes and their shadows
    // Solid, plus a dark halo on the see-through pixels next to a color: text that must stay
    // readable over any wallpaper. The halo reaches one pixel past what changed.
    Outline,
};

// Sets the alpha of the pixels in `r` from their color, so black shows the desktop. Only the
// alpha changes, so keying the same pixels again gives the same result.
void KeyOutBlack(const Frame& f, const IRect& r, OverlayKey key);

struct ScreenData;

// Lets a transparent saver redraw only what changed. Each frame the saver adds the bounding
// box of every item it is about to draw, calls Begin(), then draws every item as usual.
// Register the saver with skipsClear so the host keeps the frame between calls.
class OverlayDamage {
public:
    void Add(const IRect& box) { current.push_back(box); }
    // Joins the boxes added since the last call with those of the call before into disjoint
    // rectangles, clears them to transparent and reports them as the frame's damage. Each
    // box lies whole inside one rectangle, so drawing afterwards matches a full redraw pixel
    // for pixel. On the first call, or when the frame does not hold the last one, it clears
    // the whole frame instead.
    void Begin(const Frame& f, ScreenData& data);

private:
    void Merge(IRect box);

    std::vector<IRect> current;
    std::vector<IRect> previous;
    std::vector<IRect> rects;
    bool started = false;
};
