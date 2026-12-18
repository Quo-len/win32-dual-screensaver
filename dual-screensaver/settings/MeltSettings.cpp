#include "MeltSettings.h"
#include <vector>

constexpr int DEFAULT_MELT_DENSITY = 4;
constexpr float DEFAULT_MELT_SPEED = 1.0f;
constexpr int DEFAULT_MELT_COLUMN_WIDTH = 4;
constexpr int DEFAULT_MELT_STYLE = MELT_STYLE_DRIPS;
constexpr float DEFAULT_MELT_RESET_SEC = 6.0f;

int g_MeltDensity = DEFAULT_MELT_DENSITY;
float g_MeltSpeed = DEFAULT_MELT_SPEED;
int g_MeltColumnWidth = DEFAULT_MELT_COLUMN_WIDTH;
int g_MeltStyle = DEFAULT_MELT_STYLE;
bool g_MeltStreaks = true;
float g_MeltResetSec = DEFAULT_MELT_RESET_SEC;

namespace {
const wchar_t* const kStyleNames[MELT_STYLE_COUNT] = {
    L"Window Drips", L"Dark Void", L"Wax Smear"
};
}

std::vector<SettingItem> GetMeltSettings() {
    return {
        { L"MeltDensity", L"Melt Zones:", SettingType::Int, &g_MeltDensity, DEFAULT_MELT_DENSITY, 2, 10, 0,
            L"Maximum number of active melting zones over the desktop at once." },
        { L"MeltSpeed", L"Drip Speed:", SettingType::Float, &g_MeltSpeed, DEFAULT_MELT_SPEED, 0.4, 2.5, 1,
            L"How fast columns drip downward." },
        { L"MeltColumnWidth", L"Column Width:", SettingType::Int, &g_MeltColumnWidth, DEFAULT_MELT_COLUMN_WIDTH, 2, 10, 0,
            L"Base pixel width of each dripping column." },
        { L"MeltStyle", L"Melt Style:", SettingType::Int, &g_MeltStyle, DEFAULT_MELT_STYLE, 0, MELT_STYLE_COUNT - 1, 0,
            L"What fills the space left behind above the dripping slice.", kStyleNames, MELT_STYLE_COUNT },
        { L"MeltStreaks", L"Color Streaks", SettingType::Bool, &g_MeltStreaks, 1.0, 0, 1, 0,
            L"Drip thin bright pixel-sorting streaks from high-contrast text and UI accents." },
        { L"MeltResetSec", L"Hold / Heal (s):", SettingType::Float, &g_MeltResetSec, DEFAULT_MELT_RESET_SEC, 2.0, 15.0, 1,
            L"How long a melted zone holds before fading back to the live desktop." },
    };
}
