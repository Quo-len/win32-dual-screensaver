#pragma once
#include <windows.h>
#include <vector>
#include <cstdint>
#include <cstddef>

// Creates a w x h top-down 32-bit DIB section to select into a back-buffer DC.
// Behaves like a compatible bitmap for GDI, but lets pixel renderers write to it directly.
// Free it with DeleteBackBuffer.
HBITMAP CreateBackBuffer(HDC refDC, int w, int h);
void DeleteBackBuffer(HBITMAP bmp);

// Pixels of the back buffer selected into `dc` (pending GDI drawing is flushed first).
// Returns nullptr when the DC holds any other bitmap.
uint32_t* GetBackBufferPixels(HDC dc, int& w, int& h);

// Copies a top-down w x h 0xAARRGGBB buffer onto `dc` at (x, y).
void PresentPixels(HDC dc, int x, int y, const uint32_t* pixels, int w, int h);

// Clears `rect` on `dc` to black using fast memset when `dc` holds a full-frame back buffer.
void ClearBackBuffer(HDC dc, const RECT& rect);

// Presents a top-down srcW x srcH 0xAARRGGBB buffer scaled to dstW x dstH on `dc`.
void PresentScaledPixels(HDC dc, int dstX, int dstY, int dstW, int dstH, const uint32_t* src, int srcW, int srcH);

// Subtracts `amount` from each RGB channel (clamped at 0) and sets alpha to 0xFF.
// Used by the trail-fading screensavers.
void FadePixels(uint32_t* pixels, size_t count, uint8_t amount);

// PresentPixels followed by FadePixels, in a single pass over the buffer when `dc` is a
// back buffer from CreateBackBuffer. Trail renderers call it at the end of a frame
// instead of fading at the start of the next one.
void PresentAndFadePixels(HDC dc, int x, int y, uint32_t* pixels, int w, int h, uint8_t amount);

// 32-bit frame buffer that starts each frame black and ends up on `dc`.
// When `dc` is a back buffer from CreateBackBuffer it draws straight into it; the frame
// loop clears the back buffer to black before every render, so nothing is cleared or
// copied. Otherwise it uses its own buffer, cleared on Begin() and blitted on End().
class PixelCanvas {
public:
    void Begin(HDC dc, int x, int y, int w, int h);
    void End(HDC dc) const;
    void Clear(uint32_t rgb);
    void FillRect(int x, int y, int w, int h, uint32_t rgb);

    int Width() const { return width; }
    int Height() const { return height; }
    uint32_t* Row(int y) { return base + static_cast<size_t>(y) * stride; }
    // True when drawing goes straight into the back buffer, so earlier frames stay in it.
    bool IsDirect() const { return direct; }

private:
    std::vector<uint32_t> pixels;
    uint32_t* base = nullptr;
    size_t stride = 0;
    int width = 0;
    int height = 0;
    int originX = 0;
    int originY = 0;
    bool direct = false;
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

    // Copies the lit tiles (every tile when `all`) onto `dc` at (x, y), fades them, and
    // returns the bounding box of what was copied in `dc` coordinates (empty if nothing).
    RECT PresentAndFade(HDC dc, int x, int y, bool all);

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
