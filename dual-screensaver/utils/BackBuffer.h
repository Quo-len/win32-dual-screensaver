#pragma once
#include <windows.h>
#include <cstdint>
#include "Frame.h"

// Creates a w x h top-down 32-bit DIB section to select into a back-buffer DC.
// Behaves like a compatible bitmap for GDI, but lets pixel renderers write to it directly.
// Free it with DeleteBackBuffer.
HBITMAP CreateBackBuffer(HDC refDC, int w, int h);
void DeleteBackBuffer(HBITMAP bmp);

// Pixels of the back buffer selected into `dc` (pending GDI drawing is flushed first).
// Returns nullptr when the DC holds any other bitmap.
uint32_t* GetBackBufferPixels(HDC dc, int& w, int& h);

// The back buffer selected into `dc` as a Frame (empty when it holds any other bitmap).
// Pending GDI drawing is flushed first, so call it after GDI drawing and before writing pixels.
Frame FrameFromDC(HDC dc);

inline IRect ToIRect(const RECT& r) { return { r.left, r.top, r.right, r.bottom }; }
inline RECT ToRECT(const IRect& r) { return { r.left, r.top, r.right, r.bottom }; }
