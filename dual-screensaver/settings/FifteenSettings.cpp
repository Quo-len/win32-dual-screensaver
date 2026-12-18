#include "FifteenSettings.h"
#include <vector>

constexpr int DEFAULT_FIFTEEN_MODE = FIFTEEN_MODE_FULLSCREEN;
constexpr int DEFAULT_FIFTEEN_GRID = FIFTEEN_GRID_MIX;
constexpr int DEFAULT_FIFTEEN_COUNT = 1;
constexpr float DEFAULT_FIFTEEN_SIZE = 1.0f;
constexpr float DEFAULT_FIFTEEN_SPEED = 1.0f;
constexpr int DEFAULT_FIFTEEN_GAP_STYLE = FIFTEEN_GAP_LCD;

int g_FifteenMode = DEFAULT_FIFTEEN_MODE;
int g_FifteenGrid = DEFAULT_FIFTEEN_GRID;
int g_FifteenCount = DEFAULT_FIFTEEN_COUNT;
float g_FifteenSize = DEFAULT_FIFTEEN_SIZE;
float g_FifteenSpeed = DEFAULT_FIFTEEN_SPEED;
bool g_FifteenShowNumbers = false;
int g_FifteenGapStyle = DEFAULT_FIFTEEN_GAP_STYLE;

namespace {
const wchar_t* const kModeNames[FIFTEEN_MODE_COUNT] = {
    L"Full Screen", L"Region"
};
const wchar_t* const kGridNames[FIFTEEN_GRID_COUNT] = {
    L"3x3", L"4x4", L"5x5", L"6x6", L"Mix"
};
const wchar_t* const kGapNames[FIFTEEN_GAP_COUNT] = {
    L"Dark Void", L"LCD", L"Transparent"
};
}

std::vector<SettingItem> GetFifteenSettings() {
    return {
        { L"FifteenMode", L"Board Mode:", SettingType::Int, &g_FifteenMode, DEFAULT_FIFTEEN_MODE, 0, FIFTEEN_MODE_COUNT - 1, 0,
            L"Split the entire screen into a sliding puzzle or a floating region.", kModeNames, FIFTEEN_MODE_COUNT },
        { L"FifteenGrid", L"Grid Size:", SettingType::Int, &g_FifteenGrid, DEFAULT_FIFTEEN_GRID, 0, FIFTEEN_GRID_COUNT - 1, 0,
            L"Tile grid dimensions (3x3 up to 6x6, or Mix).", kGridNames, FIFTEEN_GRID_COUNT },
        { L"FifteenCount", L"Puzzles:", SettingType::Int, &g_FifteenCount, DEFAULT_FIFTEEN_COUNT, 1, 8, 0,
            L"Number of simultaneous sliding-tile puzzles (Window Region mode)." },
        { L"FifteenSize", L"Board Size:", SettingType::Float, &g_FifteenSize, DEFAULT_FIFTEEN_SIZE, 0.5, 3.0, 1,
            L"Size multiplier for the captured puzzle board (Window Region mode)." },
        { L"FifteenSpeed", L"Slide Speed:", SettingType::Float, &g_FifteenSpeed, DEFAULT_FIFTEEN_SPEED, 0.4, 2.5, 1,
            L"How quickly tiles shuffle and solve." },
        { L"FifteenShowNumbers", L"Show Tile Numbers", SettingType::Bool, &g_FifteenShowNumbers, 0.0, 0, 1, 0,
            L"Draw subtle tile numbers (1..15) in the corner of each tile." },
        { L"FifteenGapStyle", L"Empty Slot Look:", SettingType::Int, &g_FifteenGapStyle, DEFAULT_FIFTEEN_GAP_STYLE, 0, FIFTEEN_GAP_COUNT - 1, 0,
            L"What appears inside the empty puzzle slot.", kGapNames, FIFTEEN_GAP_COUNT },
    };
}
