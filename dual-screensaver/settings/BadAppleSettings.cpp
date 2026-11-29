#include "BadAppleSettings.h"
#include "ColorTheme.h"

constexpr int DEFAULT_BADAPPLE_THEME = COLOR_THEME_DEFAULT;

int g_BadAppleTheme = DEFAULT_BADAPPLE_THEME;

std::vector<SettingItem> GetBadAppleSettings() {
    return {
        { L"BadAppleTheme", L"Color Theme:", SettingType::Int, &g_BadAppleTheme, (double)DEFAULT_BADAPPLE_THEME, 0.0, (double)(COLOR_THEME_COUNT - 1), 0, COLOR_THEME_DESC, COLOR_THEME_NAMES, COLOR_THEME_COUNT }
    };
}
