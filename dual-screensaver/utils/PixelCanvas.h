#pragma once
#include "Frame.h"
#include <vector>
#include <cstdint>
#include <cstddef>

// Copies a top-down w x h 0xAARRGGBB buffer into the frame at (x, y).
void PresentPixels(const Frame& f, int x, int y, const uint32_t* pixels, int w, int h);

// Clears `r` (clipped to the frame) to black.
void ClearFrame(const Frame& f, const IRect& r);

// Copies a top-down srcW x srcH 0xAARRGGBB buffer, nearest-neighbor scaled to dstW x dstH.
void PresentScaledPixels(const Frame& f, int dstX, int dstY, int dstW, int dstH, const uint32_t* src, int srcW, int srcH);

// Subtracts `amount` from each RGB channel (clamped at 0) and sets alpha to 0xFF.
// Used by the trail-fading screensavers.
void FadePixels(uint32_t* pixels, size_t count, uint8_t amount);

// PresentPixels followed by FadePixels, in a single pass over the buffer. Trail renderers
// call it at the end of a frame instead of fading at the start of the next one.
void PresentAndFadePixels(const Frame& f, int x, int y, uint32_t* pixels, int w, int h, uint8_t amount);

// View of a w x h block of a frame. The frame loop clears the frame to black before every
// render unless the renderer registers with skipsClear, so nothing is cleared here.
class PixelCanvas {
public:
    void Begin(const Frame& f, int x, int y, int w, int h);
    void Clear(uint32_t rgb);
    void FillRect(int x, int y, int w, int h, uint32_t rgb);

    int Width() const { return width; }
    int Height() const { return height; }
    uint32_t* Row(int y) { return base + static_cast<size_t>(y) * stride; }

private:
    uint32_t* base = nullptr;
    size_t stride = 0;
    int width = 0;
    int height = 0;
};

// Full-window 0xAARRGGBB buffer for trail renderers: every frame it is presented and then
// faded by a fixed amount. It tracks which 32x32 tiles still hold lit pixels, so presenting
// and fading skip the parts of the screen that have already faded to black.
class TrailBuffer {
public:
    // Sizes the buffer to w x h, cleared to black. Returns true when anything changed.
    bool Resize(int w, int h, uint8_t fadeAmount);
    // Clears every pixel to black; the cleared area is presented once more.
    void Clear();

    uint32_t* Pixels() { return pixels.data(); }
    int Width() const { return width; }
    int Height() const { return height; }

    // Marks the tile holding (x, y) as lit. (x, y) must lie inside the buffer.
    void Touch(int x, int y) {
        tileLife[static_cast<size_t>(y >> TILE_SHIFT) * tilesX + (x >> TILE_SHIFT)] = lifeFrames;
    }
    // Marks every tile overlapping the inclusive pixel range, clamped to the buffer.
    void TouchRect(int x0, int y0, int x1, int y1);

    // Copies the lit tiles (every tile when `all`) into the frame at (x, y), fades them, and
    // returns the bounding box of what was copied in frame coordinates (empty if nothing).
    IRect PresentAndFade(const Frame& f, int x, int y, bool all);

private:
    static constexpr int TILE_SHIFT = 5;

    std::vector<uint32_t> pixels;
    std::vector<uint16_t> tileLife;
    int width = 0;
    int height = 0;
    int tilesX = 0;
    int tilesY = 0;
    uint8_t fade = 0;
    uint16_t lifeFrames = 0;
};
