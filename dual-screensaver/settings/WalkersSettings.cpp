#include "WalkersSettings.h"
#include <vector>

constexpr int DEFAULT_WALKERS_COUNT = 8;
constexpr double DEFAULT_WALKERS_SPEED = 1.0;
constexpr int DEFAULT_WALKERS_SCALE = 2;

int g_WalkersCount = DEFAULT_WALKERS_COUNT;
double g_WalkersSpeed = DEFAULT_WALKERS_SPEED;
int g_WalkersScale = DEFAULT_WALKERS_SCALE;
bool g_WalkersShowPlatforms = false;
bool g_WalkersShowParticles = true;
int g_WalkersColors = WALKERS_COLORS_PASTEL;

namespace {
const wchar_t* const kColorNames[WALKERS_COLORS_COUNT] = {
    L"Pastel", L"Rainbow", L"Green", L"Cyan", L"Red", L"Golden", L"Purple"
};
}

std::vector<SettingItem> GetWalkersSettings() {
    return {
        { L"WalkersCount", L"Walkers:", SettingType::Int, &g_WalkersCount, DEFAULT_WALKERS_COUNT, 2, 20, 0,
            L"Number of ASCII creatures roaming across window titlebars." },
        { L"WalkersSpeed", L"Walk Speed:", SettingType::Float, &g_WalkersSpeed, DEFAULT_WALKERS_SPEED, 0.5, 2.5, 1,
            L"Movement and animation speed of the walkers." },
        { L"WalkersScale", L"Sprite Scale:", SettingType::Int, &g_WalkersScale, DEFAULT_WALKERS_SCALE, 1, 4, 0,
            L"Pixel scale of the ASCII characters." },
        { L"WalkersShowParticles", L"Show Particles", SettingType::Bool, &g_WalkersShowParticles, 1.0, 0, 1, 0,
            L"Floating z's above sleeping walkers." },
        { L"WalkersColors", L"Colors:", SettingType::Int, &g_WalkersColors, WALKERS_COLORS_PASTEL, 0, WALKERS_COLORS_COUNT - 1, 0,
            L"Pastel mix, a slowly shifting rainbow, or one color for every walker.", kColorNames, WALKERS_COLORS_COUNT },
        { L"WalkersShowPlatforms", L"Debug: Show Platforms", SettingType::Bool, &g_WalkersShowPlatforms, 0.0, 0, 1, 0,
            L"Draws the surfaces walkers use: window edges (magenta), ledges in screen content (orange), the floor (yellow), and what they can climb: window sides (cyan) and vertical lines in screen content (green)." },
    };
}
