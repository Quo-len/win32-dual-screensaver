#include "StarSettings.h"
#include "ColorTheme.h"

constexpr int   DEFAULT_STAR_COUNT   = 800;
constexpr float DEFAULT_STAR_SPEED   = 1.0f;
constexpr int   DEFAULT_STAR_THEME   = COLOR_THEME_DEFAULT;
constexpr float DEFAULT_STAR_STREAKS = 0.0f;

int   g_StarCount   = DEFAULT_STAR_COUNT;
float g_StarSpeed   = DEFAULT_STAR_SPEED;
int   g_StarTheme   = DEFAULT_STAR_THEME;
float g_StarStreaks = DEFAULT_STAR_STREAKS;

std::vector<SettingItem> GetStarSettings() {
    return {
        { L"StarCount",   L"Star Count:",   SettingType::Int,   &g_StarCount,   (double)DEFAULT_STAR_COUNT, 100.0, 3000.0, 0 },
        { L"StarSpeed",   L"Warp Speed:",   SettingType::Float, &g_StarSpeed,   DEFAULT_STAR_SPEED,         0.2,   5.0,    1 },
        { L"StarTheme",   L"Color Theme:",  SettingType::Int,   &g_StarTheme,   (double)DEFAULT_STAR_THEME, 0.0,   (double)(COLOR_THEME_COUNT - 1), 0, COLOR_THEME_DESC, COLOR_THEME_NAMES, COLOR_THEME_COUNT },
        { L"StarStreaks", L"Warp Streaks:", SettingType::Float, &g_StarStreaks, DEFAULT_STAR_STREAKS,       0.0,   3.0,    1, L"0 = Classic dots, higher = longer light streaks" }
    };
}
