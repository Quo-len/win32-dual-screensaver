#include "framework.h"
#include "ScreensaverRegistry.h"
#include "ScreenData.h"
#include "PixelCanvas.h"
#include "../settings/BlankSettings.h"
#include <stdio.h>
#include <string.h>
#include <string>
#include <vector>

namespace {

// Scenes are cowsay-style: the away-timer speech bubble sits above the art, and the first
// art lines carry the "\" tail that points up at it. Scenes with two frames swap every second.

static const char* const COW[] = {
    R"ART(        \   ^__^)ART",
    R"ART(         \  (oo)\_______)ART",
    R"ART(            (__)\       )\/\)ART",
    R"ART(                ||----w |)ART",
    R"ART(                ||     ||)ART",
};

// "dragon-and-cow" from cowsay by Tony Monroe.
static const char* const DRAGON[] = {
    R"ART(                       \                    ^    /^)ART",
    R"ART(                        \                  / \  // \)ART",
    R"ART(                         \   |\___/|      /   \//  .\)ART",
    R"ART(                          \  /O  O  \__  /    //  | \ \           *----*)ART",
    R"ART(                            /     /  \/_/    //   |  \  \          \   |)ART",
    R"ART(                            @___@`    \/_   //    |   \   \         \/\ \)ART",
    R"ART(                           0/0/|       \/_ //     |    \    \         \  \)ART",
    R"ART(                       0/0/0/0/|        \///      |     \     \       |  |)ART",
    R"ART(                    0/0/0/0/0/_|_ /   (  //       |      \     _\     |  /)ART",
    R"ART(                 0/0/0/0/0/0/`/,_ _ _/  ) ; -.    |    _ _\.-~       /   /)ART",
    R"ART(                             ,-}        _      *-.|.-~-.           .~    ~)ART",
    R"ART(            \     \__/        `/\      /                 ~-. _ .-~      /)ART",
    R"ART(             \____(oo)           *.   }            {                   /)ART",
    R"ART(             (    (--)          .----~-.\        \-`                 .~)ART",
    R"ART(             //__\\  \__ Ack!   ///.----..<        \             _ -~)ART",
    R"ART(            //    \\               ///-._ _ _ _ _ _ _{^ - - - - ~)ART",
};

static const char* const CAT_A[] = {
    R"ART(        \          z)ART",
    R"ART(         \       Z)ART",
    R"ART(          \  /\_/\)ART",
    R"ART(            ( -.- )______)ART",
    R"ART(             > ^ <       \~~)ART",
    R"ART(            (__)(__)_____/)ART",
};

static const char* const CAT_B[] = {
    R"ART(        \        Z)ART",
    R"ART(         \         z)ART",
    R"ART(          \  /\_/\)ART",
    R"ART(            ( -.- )______)ART",
    R"ART(             > ^ <       \~~)ART",
    R"ART(            (__)(__)_____/)ART",
};

static const char* const PENGUIN_A[] = {
    R"ART(        \     ___)ART",
    R"ART(         \  _/o o\_)ART",
    R"ART(           / \ v / \)ART",
    R"ART(          / /     \ \)ART",
    R"ART(          \/|     |\/)ART",
    R"ART(            \_____/)ART",
    R"ART(            _/   \_)ART",
};

static const char* const PENGUIN_B[] = {
    R"ART(        \     ___)ART",
    R"ART(         \  _/o o\_)ART",
    R"ART(          _/ \ v / \_)ART",
    R"ART(         /  /     \  \)ART",
    R"ART(            |     |)ART",
    R"ART(            \_____/)ART",
    R"ART(            _/   \_)ART",
};

struct BlankScene {
    const char* const* frames[2];
    int rows;
    int bubbleIndent; // columns between the left edge of the art and the bubble
};

#define SCENE_FRAMES(a, b) { a, b }, static_cast<int>(sizeof(a) / sizeof(a[0]))

static const BlankScene SCENES[] = {
    { SCENE_FRAMES(COW, COW), 0 },
    { SCENE_FRAMES(DRAGON, DRAGON), 0 },
    { SCENE_FRAMES(CAT_A, CAT_B), 0 },
    { SCENE_FRAMES(PENGUIN_A, PENGUIN_B), 0 },
};
constexpr int SCENE_COUNT = static_cast<int>(sizeof(SCENES) / sizeof(SCENES[0]));

static bool SceneEnabled(int scene) {
    switch (scene) {
    case 0: return g_BlankSceneCow;
    case 1: return g_BlankSceneDragon;
    case 2: return g_BlankSceneCat;
    case 3: return g_BlankScenePenguin;
    default: return false;
    }
}

// A random enabled scene, other than `current` when there is a choice.
static int PickScene(int current) {
    std::vector<int> pool;
    for (int i = 0; i < SCENE_COUNT; ++i) {
        if (SceneEnabled(i) && i != current) pool.push_back(i);
    }
    if (pool.empty()) return SceneEnabled(current) ? current : 0;
    return pool[rand() % pool.size()];
}

struct BlankState {
    int scene = -1;
    ULONGLONG sceneStartSec = 0;
    ULONGLONG shownSecond = 0;
    RECT artRect = { 0, 0, 0, 0 };
    bool drawn = false;
};

static std::string BuildSceneText(const BlankScene& scene, int frame, const char* msg) {
    const std::string indent(static_cast<size_t>(scene.bubbleIndent), ' ');
    const size_t msgLen = strlen(msg);
    std::string text;
    text += indent + " " + std::string(msgLen - 2, '_') + "\n";
    text += indent + msg + "\n";
    text += indent + " " + std::string(msgLen - 2, '-');
    const char* const* lines = scene.frames[frame];
    for (int i = 0; i < scene.rows; ++i) {
        text += "\n";
        text += lines[i];
    }
    return text;
}

} // namespace

// The text changes once a second, so every other frame leaves the screen untouched.
void RenderBlank(HDC memDC, ScreenData* data, int width, int height, const RECT& rect) {
    auto& s = data->GetCustomState<BlankState>(4);

    const ULONGLONG elapsedSec = (GetTickCount64() - data->startTime) / 1000;
    const bool full = data->fullRedraw || !s.drawn;
    if (!full && elapsedSec == s.shownSecond) {
        data->MarkClean();
        return;
    }

    if (s.scene < 0) {
        s.scene = PickScene(-1);
        s.sceneStartSec = elapsedSec;
    } else if (g_BlankSceneMinutes > 0 && elapsedSec - s.sceneStartSec >= static_cast<ULONGLONG>(g_BlankSceneMinutes) * 60) {
        s.scene = PickScene(s.scene);
        s.sceneStartSec = elapsedSec;
    }

    const int seconds = static_cast<int>(elapsedSec % 60);
    const int minutes = static_cast<int>((elapsedSec / 60) % 60);
    const int hours = static_cast<int>(elapsedSec / 3600);

    char msg[128];
    sprintf_s(msg, "< Away from PC for %02d hours, %02d minutes, %02d seconds >", hours, minutes, seconds);
    const std::string text = BuildSceneText(SCENES[s.scene], static_cast<int>(elapsedSec & 1), msg);

    SelectObject(memDC, data->hFont);
    SetTextColor(memDC, RGB(200, 200, 200));
    SetBkMode(memDC, TRANSPARENT);

    const UINT format = DT_LEFT | DT_NOPREFIX;
    RECT calcRect = { 0, 0, 0, 0 };
    DrawTextA(memDC, text.c_str(), -1, &calcRect, DT_CALCRECT | format);

    const int artWidth = calcRect.right - calcRect.left;
    const int artHeight = calcRect.bottom - calcRect.top;

    RECT drawRect;
    drawRect.left = (width / 2) + (int)(width * 0.05f);
    if (drawRect.left + artWidth > width) drawRect.left = width - artWidth - 20;
    if (drawRect.left < 0) drawRect.left = 0;

    drawRect.right = drawRect.left + artWidth;
    drawRect.bottom = height;
    drawRect.top = drawRect.bottom - artHeight;

    // Glyphs can overhang their cell by a pixel or two.
    RECT artRect = drawRect;
    InflateRect(&artRect, 2, 2);
    IntersectRect(&artRect, &artRect, &rect);

    if (full) {
        ClearBackBuffer(memDC, rect);
    } else {
        RECT changed;
        UnionRect(&changed, &s.artRect, &artRect);
        ClearBackBuffer(memDC, changed);
        data->MarkClean();
        data->MarkDirty(changed);
    }

    DrawTextA(memDC, text.c_str(), -1, &drawRect, format);

    s.artRect = artRect;
    s.shownSecond = elapsedSec;
    s.drawn = true;
}

REGISTER_SCREENSAVER(
    4,
    L"Blank",
    "blank",
    { "blank", "none" },
    WRAP_LEGACY(RenderBlank),
    GetBlankSettings(),
    true
);
