#pragma once
#include "SettingItem.h"

extern float g_FireSpeed;
extern float g_FireIntensity;
extern int   g_FireWind;
extern bool  g_FireTransparent;

std::vector<SettingItem> GetFireSettings();
