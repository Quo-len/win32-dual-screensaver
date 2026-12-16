#pragma once
#include "SettingItem.h"

extern int g_WalkersCount;
extern double g_WalkersSpeed;
extern int g_WalkersScale;
extern bool g_WalkersShowPlatforms;

std::vector<SettingItem> GetWalkersSettings();
