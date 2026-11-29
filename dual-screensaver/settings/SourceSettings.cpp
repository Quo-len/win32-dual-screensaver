#include "SourceSettings.h"
#include "ColorTheme.h"
#include <vector>

constexpr int DEFAULT_SOURCE_SPEED = 90;
constexpr int DEFAULT_SOURCE_TYPO = 2;
constexpr int DEFAULT_SOURCE_PAUSE = 2;
constexpr int DEFAULT_SOURCE_THEME = COLOR_THEME_DEFAULT;

int g_SourceSpeed = DEFAULT_SOURCE_SPEED;
int g_SourceTypo = DEFAULT_SOURCE_TYPO;
bool g_SourceColors = true;
bool g_SourceLineNumbers = true;
int g_SourcePause = DEFAULT_SOURCE_PAUSE;
int g_SourceTheme = DEFAULT_SOURCE_THEME;

std::vector<SettingItem> GetSourceSettings() {
    return {
        { L"SourceSpeed",       L"Typing speed (chars/s):", SettingType::Int,  &g_SourceSpeed,       DEFAULT_SOURCE_SPEED, 20, 400, 0,
            L"How fast the code is typed out." },
        { L"SourceTypo",        L"Typo chance (%):",        SettingType::Int,  &g_SourceTypo,        DEFAULT_SOURCE_TYPO,  0, 10,  0,
            L"Chance per character of typing a wrong key and backspacing over it." },
        { L"SourceColors",      L"Syntax colors",           SettingType::Bool, &g_SourceColors,      1.0,                  0, 1,   0,
            L"Color keywords, types, numbers, strings, comments and preprocessor lines." },
        { L"SourceLineNumbers", L"Line numbers",            SettingType::Bool, &g_SourceLineNumbers, 1.0,                  0, 1,   0,
            L"Show a line-number gutter on the left." },
        { L"SourcePause",       L"Pause between files (s):", SettingType::Int, &g_SourcePause,       DEFAULT_SOURCE_PAUSE, 0, 10,  0,
            L"Seconds to wait after finishing a file before the next one starts." },
        { L"SourceTheme",       L"Color Theme:",            SettingType::Int,  &g_SourceTheme,       (double)DEFAULT_SOURCE_THEME, 0.0, (double)(COLOR_THEME_COUNT - 1), 0,
            COLOR_THEME_DESC, COLOR_THEME_NAMES, COLOR_THEME_COUNT }
    };
}
