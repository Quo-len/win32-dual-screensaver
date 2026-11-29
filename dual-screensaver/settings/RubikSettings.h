#pragma once
#include "SettingItem.h"

extern float g_RubikSpeed;
extern int g_RubikScramble;
extern int g_RubikSize;
extern bool g_RubikSpin;
extern bool g_RubikShowMoves;

std::vector<SettingItem> GetRubikSettings();
