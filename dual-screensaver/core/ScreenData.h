#pragma once
#include <cstdint>
#include <memory>
#include <vector>
#include "utils/Frame.h"
#include "utils/Font.h"

// A surface on the desktop, in monitor-local pixels: its top edge runs from rect.left to
// rect.right at rect.top. For a window, rect.bottom is where the window's sides end.
struct DesktopPlatform {
    IRect rect;
    uint64_t owner = 0;       // the window it belongs to; 0 for a content ledge or the floor
    int ownerLeft = 0;        // that window's left edge, to follow it when it moves
    bool climbLeft = false;   // the window's left side is uncovered from top to bottom
    bool climbRight = false;
    bool ledge = false;       // a line found in the screen's pixels (toolbar, tab bar, divider)

    bool operator==(const DesktopPlatform&) const = default;
};

// Per-window state a renderer sees. Portable: platform handles live in the host's HostScreen.
struct ScreenData {
    bool isPrimary = false;
    bool isPreview = false;
    uint64_t startTime = 0;

    // Shared scratch buffers for the cellular renderers
    int cols = 0;
    int rows = 0;
    int stride = 0;
    std::vector<unsigned char> grid;
    std::vector<unsigned char> nextGrid;
    std::vector<uint32_t> pixels;

    // Terminal font most text renderers share
    FontSpec termFont;

    // Frame damage. Before each render the whole window is marked dirty. A renderer that
    // registers with skipsClear and changes only part of the frame calls MarkClean()
    // and then MarkDirty() for each part it changed; only those parts reach the screen.
    // fullRedraw is set when the frame does not hold the renderer's previous frame
    // (new buffer, debug HUD removed), so such a renderer must draw everything that frame.
    bool fullRedraw = true;
    bool dirtyAll = true;
    std::vector<IRect> dirtyRects;

    void BeginFrameDamage() {
        dirtyAll = true;
        dirtyRects.clear();
    }
    void MarkClean() {
        dirtyAll = false;
        dirtyRects.clear();
    }
    void MarkDirty(const IRect& r) {
        if (!dirtyAll && !r.Empty()) dirtyRects.push_back(r);
    }

    // Type-safe per-screensaver isolated state cache
    std::shared_ptr<void> customState = nullptr;
    int customStateMode = -1;

    template <typename T>
    T& GetCustomState(int mode) {
        if (!customState || customStateMode != mode) {
            customState = std::make_shared<T>();
            customStateMode = mode;
        }
        return *static_cast<T*>(customState.get());
    }

    // Optional pre-captured desktop obstacle map (0 = uniform/empty, 1 = busy/obstacle),
    // populated by the host before opening a transparent window (empty in headless/preview).
    int desktopGridW = 0;
    int desktopGridH = 0;
    std::vector<uint8_t> desktopObstacles;

    // Row where a taskbar visible along the bottom of the screen begins, so a saver drawn over
    // the desktop can stand on it; 0 when there is none or it is unknown (preview, benchmark).
    int workBottom = 0;

    // The row a saver stands on: the taskbar top while it is drawn over the desktop and a
    // taskbar is shown, otherwise the frame bottom (`height`).
    int FloorY(int height, bool overDesktop) const {
        return overDesktop && workBottom > 0 && workBottom < height ? workBottom : height;
    }

    // Surfaces the host found on the desktop for savers to stand on and climb (empty in
    // headless/preview). The host replaces them when windows or screen content change and bumps
    // the version.
    std::vector<DesktopPlatform> desktopPlatforms;
    // Vertical lines in screen content that can be climbed from either side: x = left, from top
    // to bottom. Window sides are not here; they come with the platforms.
    std::vector<IRect> desktopWalls;
    int desktopPlatformsVersion = 0;

    // Copies of the desktop under the window, for savers that cut pieces out of it (Window
    // Walkers' doors). Only a host that sets canCopyDesktop serves them: a saver adds a rect to
    // desktopCopyRequests and finds its pixels (0x00RRGGBB rows, rect-sized) in desktopCopies a
    // few frames later. The saver's own drawing is not in them.
    struct DesktopCopy {
        IRect rect;
        std::vector<uint32_t> px;
    };
    bool canCopyDesktop = false;
    std::vector<IRect> desktopCopyRequests;
    std::vector<DesktopCopy> desktopCopies;

    int frameCounter = 0;
};
