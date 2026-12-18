#pragma once
#include <cstdint>

enum ColorThemeId : int {
    COLOR_THEME_DEFAULT = 0,
    COLOR_THEME_GREEN   = 1,
    COLOR_THEME_CYAN    = 2,
    COLOR_THEME_RED     = 3,
    COLOR_THEME_GOLDEN  = 4,
    COLOR_THEME_PURPLE  = 5,
    COLOR_THEME_COUNT   = 6
};

inline constexpr const wchar_t* const COLOR_THEME_NAMES[COLOR_THEME_COUNT] = {
    L"Default",
    L"Green",
    L"Cyan",
    L"Red",
    L"Golden",
    L"Purple"
};

inline constexpr const wchar_t* COLOR_THEME_DESC =
    L"0 = Default, 1 = Green, 2 = Cyan, 3 = Red, 4 = Golden, 5 = Purple";

static inline uint32_t GetColorThemeBase(int theme, uint32_t defaultRgb) {
    switch (theme) {
    case COLOR_THEME_GREEN:  return 0x14FF48;
    case COLOR_THEME_CYAN:   return 0x18E8FF;
    case COLOR_THEME_RED:    return 0xFF2838;
    case COLOR_THEME_GOLDEN: return 0xFFD028;
    case COLOR_THEME_PURPLE: return 0xB852FF;
    default:                 return defaultRgb;
    }
}

static inline uint32_t GetColorThemeHighlight(int theme, uint32_t defaultHighlight) {
    switch (theme) {
    case COLOR_THEME_GREEN:  return 0xC8FFC8;
    case COLOR_THEME_CYAN:   return 0xD6FFFF;
    case COLOR_THEME_RED:    return 0xFFD4D8;
    case COLOR_THEME_GOLDEN: return 0xFFF6C8;
    case COLOR_THEME_PURPLE: return 0xEED8FF;
    default:                 return defaultHighlight;
    }
}

static inline uint32_t ScaleRgb(uint32_t rgb, uint8_t brightness) {
    const uint32_t r = (((rgb >> 16) & 0xFFu) * brightness + 127u) / 255u;
    const uint32_t g = (((rgb >> 8)  & 0xFFu) * brightness + 127u) / 255u;
    const uint32_t b = ((rgb & 0xFFu)         * brightness + 127u) / 255u;
    return (r << 16) | (g << 8) | b;
}

static inline uint32_t ScaleColorTheme(int theme, uint8_t brightness, uint32_t defaultRgb) {
    return ScaleRgb(GetColorThemeBase(theme, defaultRgb), brightness);
}
