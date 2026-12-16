#include "ScreensaverRegistry.h"
#include <cstdint>
#include "ScreenData.h"
#include "PixelCanvas.h"
#include "GlyphAtlas.h"
#include "../settings/BlankSettings.h"
#include <stdio.h>
#include <string.h>
#include <string>
#include <vector>
#include "Random.h"
#include "Clock.h"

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

// "dragon-and-cow" from cowsay by Tony Monroe, with the tail of cowsay's "dragon", its tip
// closed on the bottom line so the cow and the dragon stand on the bottom of the screen.
static const char* const DRAGON[] = {
    R"ART(                       \                    ^    /^)ART",
    R"ART(                        \                  / \  // \)ART",
    R"ART(                         \   |\___/|      /   \//  .\)ART",
    R"ART(                          \  /O  O  \__  /    //  | \ \)ART",
    R"ART(                            /     /  \/_/    //   |  \  \)ART",
    R"ART(                            @___@`    \/_   //    |   \   \)ART",
    R"ART(                           0/0/|       \/_ //     |    \    \)ART",
    R"ART(                       0/0/0/0/|        \///      |     \     \)ART",
    R"ART(                    0/0/0/0/0/_|_ /   (  //       |      \     _\)ART",
    R"ART(                 0/0/0/0/0/0/`/,_ _ _/  ) ; -.    |    _ _\.-~        .-~~~^-.)ART",
    R"ART(                             ,-}        _      *-.|.-~-.           .~         `.)ART",
    R"ART(            \     \__/        `/\      /                 ~-. _ .-~      .-~^-.  \)ART",
    R"ART(             \____(oo)           *.   }            {                   /      \  \)ART",
    R"ART(             (    (--)          .----~-.\        \-`                 .~        \  `. \^-.)ART",
    R"ART(             //__\\  \__ Ack!   ///.----..<        \             _ -~           `.  ^-`  ^-_)ART",
    R"ART(            //    \\               ///-._ _ _ _ _ _ _{^ - - - - ~                  ~-.__,.-~)ART",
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

struct BlankScene {
    const char* const* frames[2];
    int rows;
    int bubbleIndent; // columns between the left edge of the art and the bubble
    bool centered;    // bottom-aligned in the horizontal middle instead of right of center
};

#define SCENE_FRAMES(a, b) { a, b }, static_cast<int>(sizeof(a) / sizeof((a)[0]))

static const BlankScene SCENES[] = {
    { SCENE_FRAMES(COW, COW), 0, false },
    { SCENE_FRAMES(DRAGON, DRAGON), 0, true },
    { SCENE_FRAMES(CAT_A, CAT_B), 0, false },
};
constexpr int SCENE_COUNT = static_cast<int>(sizeof(SCENES) / sizeof(SCENES[0]));

static bool SceneEnabled(int scene) {
    switch (scene) {
    case 0: return g_BlankSceneCow;
    case 1: return g_BlankSceneDragon;
    case 2: return g_BlankSceneCat;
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
    return pool[Rand() % pool.size()];
}

struct BlankState {
    int scene = -1;
    uint64_t sceneStartSec = 0;
    uint64_t shownSecond = 0;
    IRect artRect;
    bool drawn = false;
    GlyphAtlas atlas;
    FontSpec atlasFont;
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
void RenderBlank(const Frame& frame, ScreenData* data) {
    const int width = frame.width;
    const int height = frame.height;
    auto& s = data->GetCustomState<BlankState>(4);

    const uint64_t elapsedSec = (NowMs() - data->startTime) / 1000;
    const bool full = data->fullRedraw || !s.drawn;
    if (!full && elapsedSec == s.shownSecond) {
        data->MarkClean();
        return;
    }

    if (s.scene < 0) {
        s.scene = PickScene(-1);
        s.sceneStartSec = elapsedSec;
    } else if (g_BlankSceneMinutes > 0 && elapsedSec - s.sceneStartSec >= static_cast<uint64_t>(g_BlankSceneMinutes) * 60) {
        s.scene = PickScene(s.scene);
        s.sceneStartSec = elapsedSec;
    }

    const int seconds = static_cast<int>(elapsedSec % 60);
    const int minutes = static_cast<int>((elapsedSec / 60) % 60);
    const int hours = static_cast<int>(elapsedSec / 3600);

    char msg[128];
    snprintf(msg, sizeof(msg), "< Away from PC for %02d hours, %02d minutes, %02d seconds >", hours, minutes, seconds);
    const std::string text = BuildSceneText(SCENES[s.scene], static_cast<int>(elapsedSec & 1), msg);

    int artWidth = 0, artHeight = 0;
    MeasureText(data->termFont, text, artWidth, artHeight);

    IRect drawRect;
    if (SCENES[s.scene].centered) {
        drawRect.left = (width - artWidth) / 2;
    } else {
        drawRect.left = (width / 2) + (int)(width * 0.05f);
        if (drawRect.left + artWidth > width) drawRect.left = width - artWidth - 20;
    }
    if (drawRect.left < 0) drawRect.left = 0;
    // Over the desktop the scene stands on the taskbar instead of hiding behind it.
    const bool onTaskbar = g_BlankTransparent && data->workBottom > 0 && data->workBottom < height;
    drawRect.top = (onTaskbar ? data->workBottom : height) - artHeight;
    drawRect.right = drawRect.left + artWidth;
    drawRect.bottom = drawRect.top + artHeight;

    // Glyphs can overhang their cell by a pixel or two.
    const IRect artRect = IntersectRects({ drawRect.left - 2, drawRect.top - 2, drawRect.right + 2, drawRect.bottom + 2 }, frame.Bounds());

    if (full) {
        ClearFrame(frame, frame.Bounds());
    } else {
        const IRect changed = UnionRects(s.artRect, artRect);
        ClearFrame(frame, changed);
        data->MarkClean();
        data->MarkDirty(changed);
    }

    if (s.atlasFont != data->termFont) {
        s.atlas.Build(data->termFont, L' ', 95);
        s.atlasFont = data->termFont;
    }
    // Like DrawText, the text is clipped to its rectangle.
    const IRect clip = IntersectRects(drawRect, frame.Bounds());
    if (!clip.Empty()) {
        PixelCanvas canvas;
        canvas.Begin(frame, clip.left, clip.top, clip.right - clip.left, clip.bottom - clip.top);
        const int lineHeight = MeasureFont(data->termFont).height;
        int y = drawRect.top - clip.top;
        for (size_t start = 0; start <= text.size(); y += lineHeight) {
            size_t end = text.find('\n', start);
            if (end == std::string::npos) end = text.size();
            s.atlas.DrawString(canvas, drawRect.left - clip.left, y, std::string_view(text).substr(start, end - start), 0xC8C8C8);
            start = end + 1;
        }
    }

    s.artRect = artRect;
    s.shownSecond = elapsedSec;
    s.drawn = true;
}

REGISTER_SCREENSAVER(
    4,
    L"Blank",
    "blank",
    { "blank", "none" },
    WRAP_FRAME(RenderBlank),
    GetBlankSettings(),
    true,
    false,
    &g_BlankTransparent
);
