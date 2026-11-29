#pragma once
#include "SettingItem.h"

extern int   g_TextSize;
extern int   g_ClockTheme;
extern bool  g_Clock24Hour;
extern bool  g_ClockShowSeconds;
extern bool  g_ClockShowDate;
extern bool  g_ClockShowProgress;
extern float g_ClockRollSpeed;

std::vector<SettingItem> GetClockSettings();
