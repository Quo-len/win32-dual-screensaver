#pragma once
#include "SettingItem.h"

extern int g_SourceSpeed;
extern int g_SourceTypo;
extern bool g_SourceColors;
extern bool g_SourceLineNumbers;
extern int g_SourcePause;
extern int g_SourceTheme;

std::vector<SettingItem> GetSourceSettings();
