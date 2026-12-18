#pragma once
#include "SettingItem.h"

extern int g_PcbDensity;
extern float g_PcbSpeed;
extern int g_PcbColorMode;

std::vector<SettingItem> GetPcbSettings();
