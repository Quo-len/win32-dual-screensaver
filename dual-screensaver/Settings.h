#pragma once

#include <cstdint>

// Modular per-screensaver settings
#include "settings/DonutSettings.h"
#include "settings/GolSettings.h"
#include "settings/EarthSettings.h"
#include "settings/DvdSettings.h"
#include "settings/PongSettings.h"
#include "settings/MazeSettings.h"
#include "settings/ClockSettings.h"
#include "settings/PerlinSettings.h"
#include "settings/AntSettings.h"
#include "settings/CurlSettings.h"
#include "settings/TetrisSettings.h"
#include "settings/BonsaiSettings.h"
#include "settings/MatrixSettings.h"
#include "settings/FireSettings.h"
#include "settings/JuliaSettings.h"
#include "settings/StarSettings.h"
#include "settings/BadAppleSettings.h"
#include "settings/AquariumSettings.h"

// Global screensaver configuration
extern int g_ModePrimary;
extern int g_ModeSecondary;
extern int g_RandomMode;
extern uint64_t g_RandomPool;
extern const wchar_t* g_modeNames[];

void LoadSettings();
void SaveSettings();

// One bit per registered screensaver, the layout of g_RandomPool.
uint64_t AllSaversMask();
bool InRandomPool(int id);

// In random mode, picks each display's saver from the random pool (from every saver when the
// pool is empty). Draws Rand() for the primary display first, then the secondary.
void PickRandomModes();