#pragma once
#include <cstddef>
#include <cstdint>

struct IPoint {
    int x = 0;
    int y = 0;
};

// Integer rectangle, right and bottom exclusive.
struct IRect {
    int left = 0;
    int top = 0;
    int right = 0;
    int bottom = 0;

    bool Empty() const { return right <= left || bottom <= top; }
    bool operator==(const IRect&) const = default;
};

inline IRect UnionRects(const IRect& a, const IRect& b) {
    if (a.Empty()) return b;
    if (b.Empty()) return a;
    return { a.left < b.left ? a.left : b.left, a.top < b.top ? a.top : b.top,
             a.right > b.right ? a.right : b.right, a.bottom > b.bottom ? a.bottom : b.bottom };
}

inline IRect IntersectRects(const IRect& a, const IRect& b) {
    IRect r = { a.left > b.left ? a.left : b.left, a.top > b.top ? a.top : b.top,
                a.right < b.right ? a.right : b.right, a.bottom < b.bottom ? a.bottom : b.bottom };
    return r.Empty() ? IRect{} : r;
}

// The pixels a renderer draws into: top-down 0xAARRGGBB rows, `stride` pixels apart.
// On Windows it is the window's DIB back buffer; other hosts hand over their own buffer.
struct Frame {
    uint32_t* px = nullptr;
    int width = 0;
    int height = 0;
    int stride = 0;

    uint32_t* Row(int y) const { return px + static_cast<size_t>(y) * stride; }
    IRect Bounds() const { return { 0, 0, width, height }; }
};
