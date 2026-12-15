#include "ShellsSettings.h"
#include <vector>

constexpr int DEFAULT_SHELLS_COUNT = 6;
constexpr double DEFAULT_SHELLS_SPEED = 1.5;
constexpr int DEFAULT_SHELLS_COLOR = 0;

int g_ShellsCount = DEFAULT_SHELLS_COUNT;
double g_ShellsSpeed = DEFAULT_SHELLS_SPEED;
int g_ShellsColor = DEFAULT_SHELLS_COLOR;

std::vector<SettingItem> GetShellsSettings() {
    return {
        { L"ShellsCount", L"Max Shells:", SettingType::Int, &g_ShellsCount, DEFAULT_SHELLS_COUNT, 2, 12, 0,
            L"Maximum number of pop-up terminal windows open at once." },
        { L"ShellsSpeed", L"Scroll & Pop Speed:", SettingType::Float, &g_ShellsSpeed, DEFAULT_SHELLS_SPEED, 0.5, 3.0, 1,
            L"How fast text scrolls and terminals open and close." },
        { L"ShellsColor", L"Theme (0-3):", SettingType::Int, &g_ShellsColor, DEFAULT_SHELLS_COLOR, 0, 3, 0,
            L"0 = Hacker Green, 1 = Cyber Cyan, 2 = Amber, 3 = Mixed." },
    };
}
