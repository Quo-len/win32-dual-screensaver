#pragma once
#include "SettingItem.h"

extern int   g_MatrixTheme;
extern float g_MatrixSpeed;
extern bool g_MatrixTransparent;

std::vector<SettingItem> GetMatrixSettings();
