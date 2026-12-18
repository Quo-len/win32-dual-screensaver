#pragma once
#include "SettingItem.h"

extern int g_FifteenMode;
extern int g_FifteenGrid;
extern int g_FifteenCount;
extern float g_FifteenSize;
extern float g_FifteenSpeed;
extern bool g_FifteenShowNumbers;
extern int g_FifteenGapStyle;

enum FifteenBoardMode : int {
    FIFTEEN_MODE_FULLSCREEN = 0,
    FIFTEEN_MODE_REGION = 1,
    FIFTEEN_MODE_COUNT = 2
};

enum FifteenGridMode : int {
    FIFTEEN_GRID_3X3 = 0,
    FIFTEEN_GRID_4X4 = 1,
    FIFTEEN_GRID_5X5 = 2,
    FIFTEEN_GRID_6X6 = 3,
    FIFTEEN_GRID_MIX = 4,
    FIFTEEN_GRID_COUNT = 5
};

enum FifteenGapStyle : int {
    FIFTEEN_GAP_VOID = 0,
    FIFTEEN_GAP_LCD = 1,
    FIFTEEN_GAP_TRANSPARENT = 2,
    FIFTEEN_GAP_COUNT = 3
};

std::vector<SettingItem> GetFifteenSettings();
