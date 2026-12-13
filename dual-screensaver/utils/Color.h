#pragma once
#include <cstdint>

// A color in the Win32 COLORREF layout, 0x00BBGGRR, for renderers whose palettes were written
// with RGB(). Frames use 0xAARRGGBB.
using ColorRef = uint32_t;

constexpr ColorRef RgbRef(int r, int g, int b) {
    return static_cast<uint32_t>(r & 0xFF) | (static_cast<uint32_t>(g & 0xFF) << 8) | (static_cast<uint32_t>(b & 0xFF) << 16);
}
