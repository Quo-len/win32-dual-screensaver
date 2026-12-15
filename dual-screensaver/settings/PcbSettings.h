#pragma once
#include "SettingItem.h"

extern int g_PcbDensity;
extern double g_PcbSpeed;
extern int g_PcbColorMode;

std::vector<SettingItem> GetPcbSettings();
