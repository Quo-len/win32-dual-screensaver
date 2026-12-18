#pragma once
#include "SettingItem.h"

extern int g_SnowCount;
extern float g_SnowFlakeSize;
extern float g_SnowSpeed;
extern float g_SnowWind;
extern bool g_SnowAccumulate;
extern int g_SnowMaxDrift;
extern int g_SnowStyle;

enum SnowStyle : int {
    SNOW_STYLE_FROST = 0,
    SNOW_STYLE_ICE_BLUE = 1,
    SNOW_STYLE_WARM_GLOW = 2,
    SNOW_STYLE_AURORA = 3,
    SNOW_STYLE_COUNT = 4
};

std::vector<SettingItem> GetSnowSettings();
