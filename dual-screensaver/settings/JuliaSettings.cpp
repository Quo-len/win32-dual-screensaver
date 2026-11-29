#include "JuliaSettings.h"
#include "ColorTheme.h"

constexpr int   DEFAULT_JULIA_THEME = COLOR_THEME_DEFAULT;
constexpr float DEFAULT_JULIA_SPEED = 1.0f;

int   g_JuliaTheme = DEFAULT_JULIA_THEME;
float g_JuliaSpeed = DEFAULT_JULIA_SPEED;

std::vector<SettingItem> GetJuliaSettings() {
    return {
        { L"JuliaTheme", L"Color Theme:", SettingType::Int,   &g_JuliaTheme, (double)DEFAULT_JULIA_THEME, 0.0, (double)(COLOR_THEME_COUNT - 1), 0, COLOR_THEME_DESC, COLOR_THEME_NAMES, COLOR_THEME_COUNT },
        { L"JuliaSpeed", L"Speed:",       SettingType::Float, &g_JuliaSpeed, DEFAULT_JULIA_SPEED,         0.2, 4.0, 1 }
    };
}
