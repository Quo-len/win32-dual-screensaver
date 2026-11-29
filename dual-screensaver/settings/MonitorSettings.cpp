#include "MonitorSettings.h"
#include "ColorTheme.h"
#include <vector>

constexpr int DEFAULT_MONITOR_REFRESH = 1000;
constexpr int DEFAULT_MONITOR_HISTORY = 120;
constexpr int DEFAULT_MONITOR_TOP = 6;
constexpr int DEFAULT_MONITOR_THEME = COLOR_THEME_DEFAULT;

int g_MonitorRefresh = DEFAULT_MONITOR_REFRESH;
bool g_MonitorShowCores = true;
bool g_MonitorShowMemory = true;
bool g_MonitorShowGpu = true;
bool g_MonitorShowProcesses = true;
bool g_MonitorShowGraph = true;
int g_MonitorHistory = DEFAULT_MONITOR_HISTORY;
int g_MonitorTopProcesses = DEFAULT_MONITOR_TOP;
int g_MonitorTheme = DEFAULT_MONITOR_THEME;

std::vector<SettingItem> GetMonitorSettings() {
    return {
        { L"MonitorRefresh",   L"Refresh (ms):",        SettingType::Int,  &g_MonitorRefresh,      DEFAULT_MONITOR_REFRESH, 250, 2000, 0,
            L"How often the readings are sampled and the screen is redrawn. Between refreshes the screen is left untouched." },
        { L"MonitorShowCores", L"Show: CPU cores",      SettingType::Bool, &g_MonitorShowCores,    1.0, 0, 1, 0,
            L"A usage bar for every logical CPU core." },
        { L"MonitorShowMemory", L"Show: Memory",        SettingType::Bool, &g_MonitorShowMemory,   1.0, 0, 1, 0,
            L"Physical memory in use." },
        { L"MonitorShowGpu",   L"Show: GPU",            SettingType::Bool, &g_MonitorShowGpu,      1.0, 0, 1, 0,
            L"GPU 3D engine load and dedicated video memory in use." },
        { L"MonitorShowProcs", L"Show: Process list",   SettingType::Bool, &g_MonitorShowProcesses, 1.0, 0, 1, 0,
            L"The busiest processes, sorted by CPU usage." },
        { L"MonitorShowGraph", L"Show: History graph",  SettingType::Bool, &g_MonitorShowGraph,    1.0, 0, 1, 0,
            L"A scrolling graph of total CPU usage." },
        { L"MonitorHistory",   L"Graph history (s):",   SettingType::Int,  &g_MonitorHistory,      DEFAULT_MONITOR_HISTORY, 30, 300, 0,
            L"Time span covered by the history graph." },
        { L"MonitorTopProcs",  L"Top processes:",       SettingType::Int,  &g_MonitorTopProcesses, DEFAULT_MONITOR_TOP, 3, 15, 0,
            L"Rows in the process list." },
        { L"MonitorTheme",     L"Color Theme:",         SettingType::Int,  &g_MonitorTheme,        (double)DEFAULT_MONITOR_THEME, 0.0, (double)(COLOR_THEME_COUNT - 1), 0,
            COLOR_THEME_DESC, COLOR_THEME_NAMES, COLOR_THEME_COUNT }
    };
}
