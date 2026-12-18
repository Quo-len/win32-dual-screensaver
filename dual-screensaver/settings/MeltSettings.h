#pragma once
#include "SettingItem.h"

extern int g_MeltDensity;
extern float g_MeltSpeed;
extern int g_MeltColumnWidth;
extern int g_MeltStyle;
extern bool g_MeltStreaks;
extern float g_MeltResetSec;

enum MeltStyle : int {
    MELT_STYLE_DRIPS = 0,
    MELT_STYLE_VOID = 1,
    MELT_STYLE_SMEAR = 2,
    MELT_STYLE_COUNT = 3
};

std::vector<SettingItem> GetMeltSettings();
