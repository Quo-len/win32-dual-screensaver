#include "Overlay.h"
#include "PixelCanvas.h"
#include "ScreenData.h"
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
