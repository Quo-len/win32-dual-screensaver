#include "PipesSettings.h"
#include "TransparentSetting.h"
#include <vector>

bool g_PipesTransparent = false;

std::vector<SettingItem> GetPipesSettings() {
    return {
        TransparentSetting(L"PipesTransparent", &g_PipesTransparent)
    };
}
