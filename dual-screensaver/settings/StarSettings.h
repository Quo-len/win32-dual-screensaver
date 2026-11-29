#pragma once
#include "SettingItem.h"

extern int   g_StarCount;
extern float g_StarSpeed;
extern int   g_StarTheme;
extern float g_StarStreaks;

std::vector<SettingItem> GetStarSettings();
