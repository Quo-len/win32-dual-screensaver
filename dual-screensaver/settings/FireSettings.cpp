#include "FireSettings.h"
#include "TransparentSetting.h"

constexpr float DEFAULT_FIRE_SPEED     = 1.0f;
constexpr float DEFAULT_FIRE_INTENSITY = 1.0f;
constexpr int   DEFAULT_FIRE_WIND      = 0;

float g_FireSpeed     = DEFAULT_FIRE_SPEED;
float g_FireIntensity = DEFAULT_FIRE_INTENSITY;
int   g_FireWind      = DEFAULT_FIRE_WIND;
bool  g_FireTransparent = false;

std::vector<SettingItem> GetFireSettings() {
    return {
        { L"FireSpeed",     L"Flame Speed:",    SettingType::Float, &g_FireSpeed,     DEFAULT_FIRE_SPEED,          0.25, 3.0, 2 },
        { L"FireIntensity", L"Intensity:",      SettingType::Float, &g_FireIntensity, DEFAULT_FIRE_INTENSITY,      0.3,  2.0, 1 },
        { L"FireWind",      L"Wind Direction:", SettingType::Int,   &g_FireWind,      (double)DEFAULT_FIRE_WIND,  -2.0,  2.0, 0, L"-2 = Strong Left, 0 = Calm, 2 = Strong Right" },
        TransparentSetting(L"FireTransparent", &g_FireTransparent)
    };
}
