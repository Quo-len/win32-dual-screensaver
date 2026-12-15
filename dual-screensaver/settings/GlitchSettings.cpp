#include "GlitchSettings.h"
#include <vector>

constexpr double DEFAULT_GLITCH_INTENSITY = 1.0;

double g_GlitchIntensity = DEFAULT_GLITCH_INTENSITY;
bool g_GlitchColorShift = true;

std::vector<SettingItem> GetGlitchSettings() {
    return {
        { L"GlitchIntensity", L"Artifact Intensity:", SettingType::Float, &g_GlitchIntensity, DEFAULT_GLITCH_INTENSITY, 0.3, 3.0, 1,
            L"How often and how many monitor artifacts appear over the desktop." },
        { L"GlitchColorShift", L"RGB Color Artifacts", SettingType::Bool, &g_GlitchColorShift, 1.0, 0, 1, 0,
            L"Include chromatic RGB subpixel tears and neon VRAM blocks instead of monochrome static." },
    };
}
