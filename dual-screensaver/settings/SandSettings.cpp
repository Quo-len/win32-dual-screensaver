#include "SandSettings.h"
#include "ColorTheme.h"
#include "TransparentSetting.h"
#include <vector>

constexpr int DEFAULT_SAND_GRAIN = 4;
constexpr int DEFAULT_SAND_EMITTERS = 3;
constexpr int DEFAULT_SAND_RATE = 6;
constexpr int DEFAULT_SAND_LEDGES = 3;
constexpr int DEFAULT_SAND_RESET_FILL = 85;
constexpr int DEFAULT_SAND_THEME = COLOR_THEME_DEFAULT;

int g_SandGrain = DEFAULT_SAND_GRAIN;
int g_SandEmitters = DEFAULT_SAND_EMITTERS;
int g_SandRate = DEFAULT_SAND_RATE;
bool g_SandUseSand = true;
bool g_SandUseWater = true;
bool g_SandUseFire = false;
int g_SandLedges = DEFAULT_SAND_LEDGES;
int g_SandResetFill = DEFAULT_SAND_RESET_FILL;
int g_SandTheme = DEFAULT_SAND_THEME;
bool g_SandTransparent = false;

std::vector<SettingItem> GetSandSettings() {
    return {
        { L"SandGrain",     L"Grain size (px):",   SettingType::Int,  &g_SandGrain,     DEFAULT_SAND_GRAIN,     2, 8,   0,
            L"On-screen size of one sand cell. Bigger grains look chunkier and are cheaper to simulate." },
        { L"SandEmitters",  L"Emitters:",          SettingType::Int,  &g_SandEmitters,  DEFAULT_SAND_EMITTERS,  1, 6,   0,
            L"Number of pour points drifting along the top of the screen." },
        { L"SandRate",      L"Pour rate:",         SettingType::Int,  &g_SandRate,      DEFAULT_SAND_RATE,      1, 20,  0,
            L"Grains each emitter releases per frame." },
        { L"SandUseSand",   L"Material: Sand",     SettingType::Bool, &g_SandUseSand,   1.0,                    0, 1,   0,
            L"Emitters pour sand that piles up and slides off slopes." },
        { L"SandUseWater",  L"Material: Water",    SettingType::Bool, &g_SandUseWater,  1.0,                    0, 1,   0,
            L"Emitters pour water that spreads sideways and lets sand sink through it." },
        { L"SandUseFire",   L"Material: Fire",     SettingType::Bool, &g_SandUseFire,   0.0,                    0, 1,   0,
            L"Flames flare up from the piles, rise and fade out; water puts them out." },
        { L"SandLedges",    L"Ledges:",            SettingType::Int,  &g_SandLedges,    DEFAULT_SAND_LEDGES,    0, 8,   0,
            L"Random stone shelves for the material to land on and spill over." },
        { L"SandResetFill", L"Reset when full (%):", SettingType::Int, &g_SandResetFill, DEFAULT_SAND_RESET_FILL, 50, 100, 0,
            L"Clears the screen and starts over once this share of it is filled." },
        { L"SandTheme",     L"Color Theme:",       SettingType::Int,  &g_SandTheme,     (double)DEFAULT_SAND_THEME, 0.0, (double)(COLOR_THEME_COUNT - 1), 0,
            COLOR_THEME_DESC, COLOR_THEME_NAMES, COLOR_THEME_COUNT },
        TransparentSetting(L"SandTransparent", &g_SandTransparent)
    };
}
