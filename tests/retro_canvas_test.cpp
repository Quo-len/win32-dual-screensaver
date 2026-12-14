// The shared drawing and timing helpers of the arcade savers.
#include "RetroCanvas.h"
#include "Clock.h"
#include <cstdio>
#include <vector>

static int failures = 0;

static void Check(bool ok, const char* what) {
    if (!ok) {
        std::printf("FAIL: %s\n", what);
        ++failures;
    }
}

constexpr uint32_t BG = 0;
constexpr uint32_t INK = 0xFFFFFFFF;

struct Buffer {
    int w, h;
    std::vector<uint32_t> px;
    Buffer(int w_, int h_) : w(w_), h(h_), px(static_cast<size_t>(w_) * h_, BG) {}
    operator RetroCanvas() { return { px.data(), w, h }; }
    uint32_t At(int x, int y) const { return px[static_cast<size_t>(y) * w + x]; }
    int Count() const {
        int n = 0;
        for (uint32_t p : px) n += p != BG;
        return n;
    }
};

static void TestClipping() {
    Buffer b(8, 6);
    PutPixel(b, -1, 0, INK);
    PutPixel(b, 8, 0, INK);
    PutPixel(b, 0, 6, INK);
    Check(b.Count() == 0, "pixels outside the buffer are dropped");
    PutPixel(b, 7, 5, INK);
    Check(b.At(7, 5) == INK && b.Count() == 1, "the last pixel is inside");

    Buffer h(8, 6);
    DrawHLine(h, 10, -3, 2, INK);
    Check(h.Count() == 8 && h.At(0, 2) == INK && h.At(7, 2) == INK, "lines take either order and clip to the buffer");
    DrawHLine(h, 0, 7, 9, INK);
    Check(h.Count() == 8, "a row outside the buffer draws nothing");

    Buffer v(8, 6);
    DrawVLine(v, 3, 4, 1, INK);
    Check(v.Count() == 4 && v.At(3, 1) == INK && v.At(3, 4) == INK, "vertical lines include both ends");

    Buffer r(8, 6);
    FillRect(r, 6, 4, 5, 3, INK);
    Check(r.Count() == 4 && r.At(5, 3) == INK && r.At(6, 4) == INK, "rectangles include both corners");
    FillRect(r, -5, -5, 100, 100, INK);
    Check(r.Count() == 48, "a rectangle larger than the buffer fills it");
}

static void TestText() {
    const uint8_t* blank = RetroGlyph('a');
    bool allBlank = true;
    for (int i = 0; i < 7; ++i) allBlank = allBlank && blank[i] == 0;
    Check(allBlank, "characters outside the font are blank");
    Check(RetroGlyph('?') == RetroGlyph('~'), "every missing character shares the blank glyph");
    Check(RetroGlyph('A')[0] != 0, "capitals have pixels");

    Buffer one(6, 7);
    DrawRetroChar(one, 0, 0, '8', INK);
    Buffer two(12, 14);
    DrawRetroChar(two, 0, 0, '8', INK, 2);
    Check(two.Count() == one.Count() * 4, "scale 2 draws each font pixel as a 2x2 block");

    Buffer text(30, 7);
    DrawRetroText(text, 0, 0, "I I", INK);
    Buffer i(6, 7);
    DrawRetroChar(i, 0, 0, 'I', INK);
    bool same = true;
    for (int y = 0; y < 7; ++y)
        for (int x = 0; x < 6; ++x) same = same && text.At(x + 12, y) == i.At(x, y);
    Check(same, "text advances 6 pixels per character, spaces included");
}

static void TestBorder() {
    Buffer b(20, 12);
    DrawNeonBorder(b, 0, 0, 19, 11, 0xFF0000FF, 0xFF00FF00);
    Check(b.At(0, 0) == BG && b.At(1, 1) == 0xFF0000FF, "outer corners are chamfered");
    Check(b.At(2, 0) == 0xFF0000FF && b.At(0, 2) == 0xFF0000FF, "outer edges start two pixels in");
    Check(b.At(3, 2) == 0xFF00FF00 && b.At(2, 3) == 0xFF00FF00 && b.At(2, 2) == BG, "inner line sits two pixels in");
}

static void TestEffects() {
    std::vector<RetroSparkle> sparkles = { { 1, 1, 1, 0, 0, 2, INK }, { 5, 5, 0, 1, 0, 5, INK } };
    UpdateSparkles(sparkles);
    Check(sparkles.size() == 2 && sparkles[0].x == 2 && sparkles[1].y == 6, "sparkles move by their velocity");
    UpdateSparkles(sparkles);
    Check(sparkles.size() == 1 && sparkles[0].life == 2, "a sparkle disappears after maxLife ticks");
    Buffer b(8, 8);
    DrawSparkles(b, sparkles);
    Check(b.At(5, 7) == INK && b.Count() == 1, "sparkles draw one pixel each");

    struct Popup { float x, y; int timer; };
    std::vector<Popup> popups = { { 0, 10, 0 }, { 0, 10, 30 } };
    UpdatePopups(popups);
    Check(popups.size() == 2 && popups[0].y == 10 - 0.35f, "popups rise 0.35 pixels a tick");
    UpdatePopups(popups);
    Check(popups.size() == 1 && popups[0].timer == 2, "a popup disappears after 32 ticks");
}

static void TestSteps() {
    SetTestClock(true, 1000);
    uint64_t last = 1000;
    Check(CatchUpSteps(last) == 1 && last == 1000, "no time passed still runs one step");
    SetTestClock(true, 1050);
    Check(CatchUpSteps(last) == 3 && last == 1050, "one step per 16 ms");
    SetTestClock(true, 9000);
    Check(CatchUpSteps(last) == 4 && last == 9000, "a long stall runs at most 4 steps");
    SetTestClock(false);
}

int main() {
    TestClipping();
    TestText();
    TestBorder();
    TestEffects();
    TestSteps();
    if (failures == 0) std::printf("retro canvas: all checks passed\n");
    return failures == 0 ? 0 : 1;
}
