#include "PcbSettings.h"
#include <vector>

constexpr int DEFAULT_PCB_DENSITY = 12;
constexpr double DEFAULT_PCB_SPEED = 1.0;
constexpr int DEFAULT_PCB_COLOR_MODE = 0;

int g_PcbDensity = DEFAULT_PCB_DENSITY;
double g_PcbSpeed = DEFAULT_PCB_SPEED;
int g_PcbColorMode = DEFAULT_PCB_COLOR_MODE;

std::vector<SettingItem> GetPcbSettings() {
    return {
        { L"PcbDensity", L"Max Traces:", SettingType::Int, &g_PcbDensity, DEFAULT_PCB_DENSITY, 4, 24, 0,
            L"Maximum number of PCB traces routing simultaneously in empty screen zones." },
        { L"PcbSpeed", L"Routing Speed:", SettingType::Float, &g_PcbSpeed, DEFAULT_PCB_SPEED, 0.5, 3.0, 1,
            L"How fast traces grow and signal pulses travel." },
        { L"PcbColorMode", L"Palette (0-3):", SettingType::Int, &g_PcbColorMode, DEFAULT_PCB_COLOR_MODE, 0, 3, 0,
            L"0 = Emerald & Gold, 1 = Cyber Cyan, 2 = Copper Amber, 3 = Multi-Color." },
    };
}
