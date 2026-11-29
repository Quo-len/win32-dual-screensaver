#include "BlankSettings.h"
#include <vector>

constexpr int DEFAULT_BLANK_SCENE_MINUTES = 5;

bool g_BlankSceneCow = true;
bool g_BlankSceneDragon = true;
bool g_BlankSceneCat = true;
bool g_BlankScenePenguin = true;
int g_BlankSceneMinutes = DEFAULT_BLANK_SCENE_MINUTES;

std::vector<SettingItem> GetBlankSettings() {
    return {
        { L"BlankSceneCow",     L"Scene: Cow",             SettingType::Bool, &g_BlankSceneCow,     1.0, 0, 1, 0,
            L"Include the classic cowsay cow in the random scene pool." },
        { L"BlankSceneDragon",  L"Scene: Dragon vs Cow",   SettingType::Bool, &g_BlankSceneDragon,  1.0, 0, 1, 0,
            L"Include the classic cowsay dragon-and-cow scene in the random scene pool." },
        { L"BlankSceneCat",     L"Scene: Sleepy Cat",      SettingType::Bool, &g_BlankSceneCat,     1.0, 0, 1, 0,
            L"Include a cat snoozing while you are away in the random scene pool." },
        { L"BlankScenePenguin", L"Scene: Penguin",         SettingType::Bool, &g_BlankScenePenguin, 1.0, 0, 1, 0,
            L"Include a waddling penguin in the random scene pool." },
        { L"BlankSceneMinutes", L"New scene every (min):", SettingType::Int,  &g_BlankSceneMinutes, DEFAULT_BLANK_SCENE_MINUTES, 0, 120, 0,
            L"Minutes before switching to another random scene from the enabled ones. 0 keeps one scene for the whole session." }
    };
}
