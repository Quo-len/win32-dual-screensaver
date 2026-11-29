#include "ClockSettings.h"
#include "ColorTheme.h"
#include <vector>

constexpr int   DEFAULT_TEXTSIZE           = 20;
constexpr int   DEFAULT_CLOCK_THEME        = COLOR_THEME_DEFAULT;
constexpr bool  DEFAULT_CLOCK_24HOUR       = true;
constexpr bool  DEFAULT_CLOCK_SHOW_SECONDS = true;
constexpr bool  DEFAULT_CLOCK_SHOW_DATE    = true;
constexpr bool  DEFAULT_CLOCK_SHOW_PROG    = true;
constexpr float DEFAULT_CLOCK_ROLL_SPEED   = 1.0f;

int   g_TextSize          = DEFAULT_TEXTSIZE;
int   g_ClockTheme        = DEFAULT_CLOCK_THEME;
bool  g_Clock24Hour       = DEFAULT_CLOCK_24HOUR;
bool  g_ClockShowSeconds  = DEFAULT_CLOCK_SHOW_SECONDS;
bool  g_ClockShowDate     = DEFAULT_CLOCK_SHOW_DATE;
bool  g_ClockShowProgress = DEFAULT_CLOCK_SHOW_PROG;
float g_ClockRollSpeed    = DEFAULT_CLOCK_ROLL_SPEED;

std::vector<SettingItem> GetClockSettings() {
    return {
        { L"TextSize",          L"Text Size:",    SettingType::Int,   &g_TextSize,          DEFAULT_TEXTSIZE,                  8.0, 120.0, 0 },
        { L"ClockTheme",        L"Color Theme:",  SettingType::Int,   &g_ClockTheme,        (double)DEFAULT_CLOCK_THEME,       0.0, (double)(COLOR_THEME_COUNT - 1), 0, COLOR_THEME_DESC, COLOR_THEME_NAMES, COLOR_THEME_COUNT },
        { L"Clock24Hour",       L"24-Hour Format",SettingType::Bool,  &g_Clock24Hour,       (double)DEFAULT_CLOCK_24HOUR,      0.0, 1.0, 0 },
        { L"ClockShowSeconds",  L"Show Seconds",  SettingType::Bool,  &g_ClockShowSeconds,  (double)DEFAULT_CLOCK_SHOW_SECONDS,0.0, 1.0, 0 },
        { L"ClockShowDate",     L"Show Date",     SettingType::Bool,  &g_ClockShowDate,     (double)DEFAULT_CLOCK_SHOW_DATE,   0.0, 1.0, 0 },
        { L"ClockShowProgress", L"Seconds Bar",   SettingType::Bool,  &g_ClockShowProgress, (double)DEFAULT_CLOCK_SHOW_PROG,   0.0, 1.0, 0 },
        { L"ClockRollSpeed",    L"Roll Speed:",   SettingType::Float, &g_ClockRollSpeed,    DEFAULT_CLOCK_ROLL_SPEED,          0.4, 2.5, 1 }
    };
}
