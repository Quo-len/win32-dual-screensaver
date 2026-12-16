#include "WalkersSettings.h"
#include <vector>

constexpr int DEFAULT_WALKERS_COUNT = 8;
constexpr double DEFAULT_WALKERS_SPEED = 1.0;
constexpr int DEFAULT_WALKERS_SCALE = 2;

int g_WalkersCount = DEFAULT_WALKERS_COUNT;
double g_WalkersSpeed = DEFAULT_WALKERS_SPEED;
int g_WalkersScale = DEFAULT_WALKERS_SCALE;
bool g_WalkersShowPlatforms = false;

std::vector<SettingItem> GetWalkersSettings() {
    return {
        { L"WalkersCount", L"Walkers:", SettingType::Int, &g_WalkersCount, DEFAULT_WALKERS_COUNT, 2, 20, 0,
            L"Number of ASCII creatures roaming across window titlebars." },
        { L"WalkersSpeed", L"Walk Speed:", SettingType::Float, &g_WalkersSpeed, DEFAULT_WALKERS_SPEED, 0.5, 2.5, 1,
            L"Movement and animation speed of the walkers." },
        { L"WalkersScale", L"Sprite Scale:", SettingType::Int, &g_WalkersScale, DEFAULT_WALKERS_SCALE, 1, 4, 0,
            L"Pixel scale of the ASCII characters." },
        { L"WalkersShowPlatforms", L"Debug: Show Platforms", SettingType::Bool, &g_WalkersShowPlatforms, 0.0, 0, 1, 0,
            L"Draws the window edges the walkers can stand on (magenta) and the floor (yellow)." },
    };
}
