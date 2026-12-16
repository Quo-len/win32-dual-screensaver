#include "MatrixSettings.h"
#include "ColorTheme.h"
#include "TransparentSetting.h"

constexpr int   DEFAULT_MATRIX_THEME = COLOR_THEME_DEFAULT;
constexpr float DEFAULT_MATRIX_SPEED = 1.0f;

int   g_MatrixTheme = DEFAULT_MATRIX_THEME;
float g_MatrixSpeed = DEFAULT_MATRIX_SPEED;
bool  g_MatrixTransparent = false;

std::vector<SettingItem> GetMatrixSettings() {
    return {
        { L"MatrixTheme", L"Color Theme:", SettingType::Int,   &g_MatrixTheme, (double)DEFAULT_MATRIX_THEME, 0.0, (double)(COLOR_THEME_COUNT - 1), 0, COLOR_THEME_DESC, COLOR_THEME_NAMES, COLOR_THEME_COUNT },
        { L"MatrixSpeed", L"Fall Speed:",  SettingType::Float, &g_MatrixSpeed, DEFAULT_MATRIX_SPEED,         0.25, 3.0, 2 },
        TransparentSetting(L"MatrixTransparent", &g_MatrixTransparent)
    };
}
