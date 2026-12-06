#pragma once
#include <cstdint>

// A color in the Win32 COLORREF layout, 0x00BBGGRR, for renderers whose palettes were written
// with RGB(). Frames use 0xRRGGBB; convert with RefToRgb.
using ColorRef = uint32_t;

constexpr ColorRef RgbRef(int r, int g, int b) {
    return static_cast<uint32_t>(r & 0xFF) | (static_cast<uint32_t>(g & 0xFF) << 8) | (static_cast<uint32_t>(b & 0xFF) << 16);
}
constexpr uint8_t RefR(ColorRef c) { return static_cast<uint8_t>(c & 0xFF); }
constexpr uint8_t RefG(ColorRef c) { return static_cast<uint8_t>((c >> 8) & 0xFF); }
constexpr uint8_t RefB(ColorRef c) { return static_cast<uint8_t>((c >> 16) & 0xFF); }
constexpr uint32_t RefToRgb(ColorRef c) { return (static_cast<uint32_t>(RefR(c)) << 16) | (static_cast<uint32_t>(RefG(c)) << 8) | RefB(c); }
