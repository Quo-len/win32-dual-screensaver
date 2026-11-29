#pragma once
#include "SettingItem.h"

extern bool g_BlankSceneCow;
extern bool g_BlankSceneDragon;
extern bool g_BlankSceneCat;
extern bool g_BlankScenePenguin;
extern int g_BlankSceneMinutes;

std::vector<SettingItem> GetBlankSettings();
