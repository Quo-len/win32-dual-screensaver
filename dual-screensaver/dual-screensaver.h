#pragma once

#include "resource.h"
#include <windows.h>

struct ScreenData;

#include "ScreensaverRegistry.h"

extern const wchar_t* g_modeNames[];
extern int g_numScreensavers;

extern int g_TextSize;
extern int g_Speed;
extern bool g_ShowDebugHUD;
void initPerlin(unsigned int seed, int* perm);
