#include "SnowSettings.h"
#include <vector>

constexpr int DEFAULT_SNOW_COUNT = 40;
constexpr float DEFAULT_SNOW_FLAKE_SIZE = 1.0f;
constexpr float DEFAULT_SNOW_SPEED = 1.0f;
constexpr float DEFAULT_SNOW_WIND = 0.6f;
constexpr int DEFAULT_SNOW_MAX_DRIFT = 24;
constexpr int DEFAULT_SNOW_STYLE = SNOW_STYLE_FROST;

int g_SnowCount = DEFAULT_SNOW_COUNT;
float g_SnowFlakeSize = DEFAULT_SNOW_FLAKE_SIZE;
float g_SnowSpeed = DEFAULT_SNOW_SPEED;
float g_SnowWind = DEFAULT_SNOW_WIND;
bool g_SnowAccumulate = true;
int g_SnowMaxDrift = DEFAULT_SNOW_MAX_DRIFT;
int g_SnowStyle = DEFAULT_SNOW_STYLE;

namespace {
const wchar_t* const kStyleNames[SNOW_STYLE_COUNT] = {
    L"Pure Frost", L"Ice Blue", L"Warm Glow", L"Aurora"
};
}

std::vector<SettingItem> GetSnowSettings() {
    return {
        { L"SnowCount", L"Snowflakes:", SettingType::Int, &g_SnowCount, DEFAULT_SNOW_COUNT, 12, 96, 0,
            L"Number of procedurally generated snowflakes drifting across the screen." },
        { L"SnowFlakeSize", L"Crystal Size:", SettingType::Float, &g_SnowFlakeSize, DEFAULT_SNOW_FLAKE_SIZE, 0.5, 2.0, 1,
            L"Scale of the big unique 6-fold ice crystals." },
        { L"SnowSpeed", L"Fall Speed:", SettingType::Float, &g_SnowSpeed, DEFAULT_SNOW_SPEED, 0.3, 2.5, 1,
            L"Downward drift and tumbling speed of the snowfall." },
        { L"SnowWind", L"Wind & Gusts:", SettingType::Float, &g_SnowWind, DEFAULT_SNOW_WIND, 0.0, 2.5, 1,
            L"Strength of horizontal breezes and swirling gusts." },
        { L"SnowAccumulate", L"Pile on Windows", SettingType::Bool, &g_SnowAccumulate, 1.0, 0, 1, 0,
            L"Accumulate snowdrifts on window titlebars and the taskbar, spilling off corners." },
        { L"SnowMaxDrift", L"Max Drift Height:", SettingType::Int, &g_SnowMaxDrift, DEFAULT_SNOW_MAX_DRIFT, 8, 48, 0,
            L"Maximum snowbank thickness on window edges and the taskbar." },
        { L"SnowStyle", L"Color Style:", SettingType::Int, &g_SnowStyle, DEFAULT_SNOW_STYLE, 0, SNOW_STYLE_COUNT - 1, 0,
            L"Color palette for ice crystals, facet glints and snowbanks.", kStyleNames, SNOW_STYLE_COUNT },
    };
}
