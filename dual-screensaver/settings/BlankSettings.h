#pragma once
#include "SettingItem.h"

extern bool g_BlankSceneCow;
extern bool g_BlankSceneDragon;
extern bool g_BlankSceneCat;
extern int g_BlankSceneMinutes;
extern bool g_BlankTransparent;

std::vector<SettingItem> GetBlankSettings();
