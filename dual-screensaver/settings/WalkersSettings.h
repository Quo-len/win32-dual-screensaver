#pragma once
#include "SettingItem.h"

extern int g_WalkersCount;
extern double g_WalkersSpeed;
extern int g_WalkersScale;
extern bool g_WalkersShowPlatforms;
extern bool g_WalkersShowParticles;
extern int g_WalkersColors;

// g_WalkersColors: the pastel mix, a slow rainbow, or one of the shared theme colors for all.
enum WalkersColorMode : int {
    WALKERS_COLORS_PASTEL = 0,
    WALKERS_COLORS_RAINBOW = 1,
    WALKERS_COLORS_FIRST_THEME = 2, // 2.. = COLOR_THEME_GREEN..COLOR_THEME_PURPLE
    WALKERS_COLORS_COUNT = 7
};

std::vector<SettingItem> GetWalkersSettings();
