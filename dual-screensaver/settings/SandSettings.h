#pragma once
#include "SettingItem.h"

extern int g_SandGrain;
extern int g_SandEmitters;
extern int g_SandRate;
extern bool g_SandUseSand;
extern bool g_SandUseWater;
extern bool g_SandUseFire;
extern int g_SandLedges;
extern int g_SandResetFill;
extern int g_SandTheme;
extern bool g_SandTransparent;

std::vector<SettingItem> GetSandSettings();
