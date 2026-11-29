#pragma once
#include "SettingItem.h"

extern int g_PendulumCount;
extern float g_PendulumSpread;
extern int g_PendulumTrail;
extern float g_PendulumSpeed;
extern bool g_PendulumShowArms;
extern int g_PendulumRestart;
extern int g_PendulumTheme;

std::vector<SettingItem> GetPendulumSettings();
