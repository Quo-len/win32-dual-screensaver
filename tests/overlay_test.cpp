// The drawing helpers of the transparent savers: keying out black and redrawing only what changed.
#include "Overlay.h"
#include "ScreenData.h"
#include <cstdio>
#include <initializer_list>
#include <vector>

static int failures = 0;

static void Check(bool ok, const char* what) {
    if (!ok) {
        std::printf("FAIL: %s\n", what);
        ++failures;
    }
}

struct Buffer {
    int w, h;
    std::vector<uint32_t> px;
    Buffer(int w_, int h_, uint32_t fill) : w(w_), h(h_), px(static_cast<size_t>(w_) * h_, fill) {}
    Frame AsFrame() { return { px.data(), w, h, w }; }
    uint32_t& At(int x, int y) { return px[static_cast<size_t>(y) * w + x]; }
};

static void TestKeyOutBlack() {
    Buffer b(4, 1, 0xFF000000u);
    b.At(1, 0) = 0xFF804020u;
    b.At(2, 0) = 0xFF102030u;
    b.At(3, 0) = 0xFF000000u;
    Buffer solid = b;
    KeyOutBlack(b.AsFrame(), { 0, 0, 3, 1 }, OverlayKey::Glow);
    Check(b.At(0, 0) == 0x00000000u, "glow: black becomes fully transparent");
    Check(b.At(1, 0) == 0x80804020u, "glow: alpha is the brightest channel");
    Check(b.At(2, 0) == 0x30102030u, "glow: dark colors stay faint");
    Check(b.At(3, 0) == 0xFF000000u, "glow: pixels outside the rectangle are untouched");

    KeyOutBlack(solid.AsFrame(), solid.AsFrame().Bounds(), OverlayKey::Solid);
    Check(solid.At(0, 0) == 0x00000000u, "solid: black becomes fully transparent");
    Check(solid.At(2, 0) == 0xFF102030u, "solid: any color stays opaque");
}

// Wide rows go through the 4-pixel fast path; every pixel must match the per-pixel rule.
static void TestKeyOutBlackWide() {
    const uint32_t samples[] = { 0x00000000u, 0xFF000000u, 0xFF0000FFu, 0xFF00FF00u, 0xFFFF0000u, 0xFF010203u,
                                 0x7F808080u, 0xFFFFFFFFu, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u,
                                 0xFF203040u, 0xFF402010u, 0x12345678u, 0xFF000001u, 0xFFC80000u };
    for (OverlayKey key : { OverlayKey::Glow, OverlayKey::Solid }) {
        Buffer b(17, 1, 0);
        for (int x = 0; x < 17; ++x) b.At(x, 0) = samples[x];
        KeyOutBlack(b.AsFrame(), b.AsFrame().Bounds(), key);
        bool ok = true;
        for (int x = 0; x < 17; ++x) {
            const uint32_t rgb = samples[x] & 0x00FFFFFFu;
            uint32_t a = 0;
            if (key == OverlayKey::Solid) {
                a = rgb != 0 ? 255u : 0u;
            } else {
                const uint32_t r = rgb >> 16, g = (rgb >> 8) & 0xFF, bl = rgb & 0xFF;
                a = r > g ? (r > bl ? r : bl) : (g > bl ? g : bl);
            }
            ok = ok && b.At(x, 0) == ((a << 24) | rgb);
        }
        Check(ok, key == OverlayKey::Glow ? "glow: wide rows match per-pixel keying" : "solid: wide rows match per-pixel keying");
    }
}

static void TestBlendPremul() {
    uint32_t dst = 0;
    BlendPremul(dst, PremulARGB(128, 255, 0, 0));
    Check(dst == 0x80800000u, "blend over transparent copies the color");
    BlendPremul(dst, 0xFF00FF00u);
    Check(dst == 0xFF00FF00u, "opaque source replaces the pixel");
}

static void TestOverlayDamage() {
    Buffer b(32, 16, 0xFFFFFFFFu);
    ScreenData data;
    OverlayDamage damage;

    data.fullRedraw = false;
    damage.Add({ 2, 2, 6, 6 });
    damage.Begin(b.AsFrame(), data);
    Check(b.At(31, 15) == 0, "first call clears the whole frame");
    Check(data.dirtyAll, "first call reports the whole frame");

    b.At(3, 3) = 0xFF123456u;
    b.At(20, 10) = 0xFF654321u;
    data.BeginFrameDamage();
    damage.Add({ 4, 4, 8, 8 });
    damage.Begin(b.AsFrame(), data);
    Check(b.At(3, 3) == 0, "last frame's box is cleared");
    Check(b.At(20, 10) == 0xFF654321u, "pixels outside every box are kept");
    Check(!data.dirtyAll && data.dirtyRects.size() == 1, "overlapping boxes merge into one rectangle");
    if (data.dirtyRects.size() == 1) {
        const IRect& r = data.dirtyRects[0];
        Check(r.left == 2 && r.top == 2 && r.right == 8 && r.bottom == 8, "merged rectangle covers both boxes");
    }

    data.BeginFrameDamage();
    damage.Add({ 20, 10, 22, 12 });
    damage.Begin(b.AsFrame(), data);
    Check(data.dirtyRects.size() == 2, "disjoint boxes stay separate");
    Check(b.At(20, 10) == 0, "new box is cleared");

    data.BeginFrameDamage();
    data.fullRedraw = true;
    damage.Begin(b.AsFrame(), data);
    Check(data.dirtyAll, "fullRedraw redraws the whole frame");
}

int main() {
    TestKeyOutBlack();
    TestKeyOutBlackWide();
    TestBlendPremul();
    TestOverlayDamage();
    if (failures == 0) std::printf("overlay: all checks passed\n");
    return failures == 0 ? 0 : 1;
}
