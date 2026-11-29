#include "PendulumSettings.h"
#include "ColorTheme.h"
#include <vector>

constexpr int DEFAULT_PENDULUM_COUNT = 20;
constexpr float DEFAULT_PENDULUM_SPREAD = 0.0001f;
constexpr int DEFAULT_PENDULUM_TRAIL = 5;
constexpr float DEFAULT_PENDULUM_SPEED = 1.0f;
constexpr int DEFAULT_PENDULUM_RESTART = 60;
constexpr int DEFAULT_PENDULUM_THEME = COLOR_THEME_DEFAULT;

int g_PendulumCount = DEFAULT_PENDULUM_COUNT;
float g_PendulumSpread = DEFAULT_PENDULUM_SPREAD;
int g_PendulumTrail = DEFAULT_PENDULUM_TRAIL;
float g_PendulumSpeed = DEFAULT_PENDULUM_SPEED;
bool g_PendulumShowArms = true;
int g_PendulumRestart = DEFAULT_PENDULUM_RESTART;
int g_PendulumTheme = DEFAULT_PENDULUM_THEME;

std::vector<SettingItem> GetPendulumSettings() {
    return {
        { L"PendulumCount",   L"Pendulums:",            SettingType::Int,   &g_PendulumCount,    DEFAULT_PENDULUM_COUNT,  2, 60,  0,
            L"How many pendulums start out almost together." },
        { L"PendulumSpread",  L"Start difference (rad):", SettingType::Float, &g_PendulumSpread, DEFAULT_PENDULUM_SPREAD, 0.00001, 0.01, 5,
            L"Angle between neighbouring pendulums at the start. Smaller keeps them together longer before chaos splits them apart." },
        { L"PendulumTrail",   L"Trail length:",         SettingType::Int,   &g_PendulumTrail,    DEFAULT_PENDULUM_TRAIL,  1, 10,  0,
            L"How long the trails glow before fading out (1 = short, 10 = very long)." },
        { L"PendulumSpeed",   L"Speed:",                SettingType::Float, &g_PendulumSpeed,    DEFAULT_PENDULUM_SPEED,  0.25, 3.0, 2,
            L"Simulation speed relative to real time." },
        { L"PendulumArms",    L"Show arms",             SettingType::Bool,  &g_PendulumShowArms, 1.0,                     0, 1,   0,
            L"Draw the rods and bobs on top of the trails." },
        { L"PendulumRestart", L"Restart after (s):",    SettingType::Int,   &g_PendulumRestart,  DEFAULT_PENDULUM_RESTART, 10, 300, 0,
            L"Seconds before starting over from a new random position." },
        { L"PendulumTheme",   L"Color Theme:",          SettingType::Int,   &g_PendulumTheme,    (double)DEFAULT_PENDULUM_THEME, 0.0, (double)(COLOR_THEME_COUNT - 1), 0,
            COLOR_THEME_DESC, COLOR_THEME_NAMES, COLOR_THEME_COUNT }
    };
}
