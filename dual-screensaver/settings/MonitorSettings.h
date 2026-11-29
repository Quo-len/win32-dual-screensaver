#pragma once
#include "SettingItem.h"

extern int g_MonitorRefresh;
extern bool g_MonitorShowCores;
extern bool g_MonitorShowMemory;
extern bool g_MonitorShowGpu;
extern bool g_MonitorShowProcesses;
extern bool g_MonitorShowGraph;
extern int g_MonitorHistory;
extern int g_MonitorTopProcesses;
extern int g_MonitorTheme;

std::vector<SettingItem> GetMonitorSettings();
