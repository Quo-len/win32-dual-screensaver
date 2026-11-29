#include "RubikSettings.h"
#include <vector>

constexpr float DEFAULT_RUBIK_SPEED = 3.0f;
constexpr int DEFAULT_RUBIK_SCRAMBLE = 25;
constexpr int DEFAULT_RUBIK_SIZE = 65;

float g_RubikSpeed = DEFAULT_RUBIK_SPEED;
int g_RubikScramble = DEFAULT_RUBIK_SCRAMBLE;
int g_RubikSize = DEFAULT_RUBIK_SIZE;
bool g_RubikSpin = true;
bool g_RubikShowMoves = true;

std::vector<SettingItem> GetRubikSettings() {
    return {
        { L"RubikSpeed",     L"Solve speed (moves/s):", SettingType::Float, &g_RubikSpeed,     DEFAULT_RUBIK_SPEED,    0.5, 10.0, 1,
            L"Face turns per second while solving. Scrambling runs three times faster." },
        { L"RubikScramble",  L"Scramble moves:",        SettingType::Int,   &g_RubikScramble,  DEFAULT_RUBIK_SCRAMBLE, 10, 40,   0,
            L"Random face turns used to scramble the cube before each solve." },
        { L"RubikSize",      L"Cube size (%):",         SettingType::Int,   &g_RubikSize,      DEFAULT_RUBIK_SIZE,     30, 90,   0,
            L"Size of the cube relative to the shorter side of the screen." },
        { L"RubikSpin",      L"Slowly turn the cube",   SettingType::Bool,  &g_RubikSpin,      1.0,                    0, 1,     0,
            L"Rotate the whole cube so every side comes into view." },
        { L"RubikShowMoves", L"Show moves",             SettingType::Bool,  &g_RubikShowMoves, 1.0,                    0, 1,     0,
            L"Show the solving stage, move counter and the move sequence under the cube." }
    };
}
