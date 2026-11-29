#include "EarthSettings.h"
#include "ColorTheme.h"
#include <vector>

constexpr float DEFAULT_EARTHSPEED = 0.05f;
constexpr int   DEFAULT_EARTH_THEME = COLOR_THEME_DEFAULT;

float g_EarthSpeed = DEFAULT_EARTHSPEED;
int   g_EarthTheme = DEFAULT_EARTH_THEME;

std::vector<SettingItem> GetEarthSettings() {
    return {
        { L"EarthTheme", L"Color Theme:", SettingType::Int,   &g_EarthTheme, (double)DEFAULT_EARTH_THEME, 0.0, (double)(COLOR_THEME_COUNT - 1), 0, COLOR_THEME_DESC, COLOR_THEME_NAMES, COLOR_THEME_COUNT },
        { L"EarthSpeed", L"Spin:",        SettingType::Float, &g_EarthSpeed, DEFAULT_EARTHSPEED,          0.001, 1.0, 3 }
    };
}
