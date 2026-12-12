#pragma once
#include <windows.h>
#include <cstdint>
#include "Frame.h"

// Creates a w x h top-down 32-bit DIB section to select into a back-buffer DC.
// Behaves like a compatible bitmap for GDI, but lets pixel renderers write to it directly.
// Free it with DeleteBackBuffer.
HBITMAP CreateBackBuffer(HDC refDC, int w, int h);
void DeleteBackBuffer(HBITMAP bmp);

// A memory DC with a back buffer selected into it.
struct DibSurface {
    HDC dc = NULL;
    HBITMAP bmp = NULL;
    HGDIOBJ oldBmp = NULL;
    int w = 0;
    int h = 0;

    bool Matches(int width, int height) const { return dc && w == width && h == height; }
    // Makes the surface width x height, recreating it only when the size changed.
    // Returns true when it was recreated (its pixels are then undefined).
    bool Ensure(HDC refDC, int width, int height);
    void Release();
};

// Pixels of the back buffer selected into `dc` (pending GDI drawing is flushed first).
// Returns nullptr when the DC holds any other bitmap.
uint32_t* GetBackBufferPixels(HDC dc, int& w, int& h);

// The back buffer selected into `dc` as a Frame (empty when it holds any other bitmap).
// Pending GDI drawing is flushed first, so call it after GDI drawing and before writing pixels.
Frame FrameFromDC(HDC dc);

inline IRect ToIRect(const RECT& r) { return { r.left, r.top, r.right, r.bottom }; }
inline RECT ToRECT(const IRect& r) { return { r.left, r.top, r.right, r.bottom }; }
