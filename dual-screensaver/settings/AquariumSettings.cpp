#include "AquariumSettings.h"

constexpr float DEFAULT_AQUA_FISH_DENSITY = 1.0f;

float g_AquaFishDensity = DEFAULT_AQUA_FISH_DENSITY;

std::vector<SettingItem> GetAquariumSettings() {
    return {
        { L"AquaFishDensity", L"Fish Density:", SettingType::Float, &g_AquaFishDensity, DEFAULT_AQUA_FISH_DENSITY, 0.2, 3.0, 1 }
    };
}
