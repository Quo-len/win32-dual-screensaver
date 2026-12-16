#pragma once
#include <vector>
#include <string>
#include <cstdint>
#include "settings/SettingItem.h"
#include "utils/Frame.h"
#include "utils/Overlay.h"

struct ScreenData;

// Unified render context passed to screensavers
struct RenderContext {
    ScreenData* data = nullptr;
    int width = 0;
    int height = 0;

    // The pixels to draw into.
    Frame frame;

    // Pre-calculated terminal font metrics (Consolas)
    int charWidth = 0;
    int charHeight = 0;
    int termCols = 0;
    int termRows = 0;

    // Sets the terminal cell size and the grid it gives at width x height; ignored unless both
    // are positive, so set width and height first.
    void SetCell(int cellW, int cellH) {
        if (cellW <= 0 || cellH <= 0) return;
        charWidth = cellW;
        charHeight = cellH;
        termCols = width / cellW;
        termRows = height / cellH;
    }

    // Smooth frame timing
    float deltaTime = 0.033f;
    double totalTime = 0.0;
    uint64_t frameIndex = 0;
};

// Render function pointer taking unified RenderContext
typedef void (*RenderCtxFn)(const RenderContext& ctx);

// Adapts a portable `void fn(const Frame&, ScreenData*)` renderer, which draws into the
// frame's pixels only (no GDI), to the registry's RenderContext signature.
#define WRAP_FRAME(fn) [](const RenderContext& ctx) { fn(ctx.frame, ctx.data); }

// Metadata & execution descriptor for a screensaver
struct ScreensaverDef {
    int id;
    const wchar_t* name;
    const char* codeName;
    std::vector<std::string> aliases;
    RenderCtxFn render;
    std::vector<SettingItem> settings;
    bool skipsClear = false;
    bool transparent = false;          // always drawn over the desktop
    // Savers that draw on black can offer a "Transparent" setting (TransparentSetting): while
    // it is on the window is see-through and the host keys out black after every frame.
    const bool* transparentOption = nullptr;
    OverlayKey overlayKey = OverlayKey::Glow;

    bool IsTransparent() const { return transparent || (transparentOption && *transparentOption); }
};

namespace ScreensaverRegistry {
    void Register(const ScreensaverDef& def);
    const std::vector<ScreensaverDef>& GetAll();
    int GetCount();
    const ScreensaverDef* GetById(int id);
    const ScreensaverDef* FindByAlias(const wchar_t* alias);
    const ScreensaverDef* FindByAlias(const char* alias);
    void Execute(int id, const RenderContext& ctx);
    // After a frame of `def`: keys out black in what changed when its Transparent setting is on.
    void KeyOptionalTransparency(const ScreensaverDef* def, const Frame& frame, ScreenData& data);
    // Keys out black in the part of `frame` that `data` reports as changed. Outline keying
    // widens the reported rectangles by its one-pixel halo.
    void KeyChangedArea(OverlayKey key, const Frame& frame, ScreenData& data);
}

// Helper struct for automatic self-registration at static initialization time
struct ScreensaverRegistrar {
    ScreensaverRegistrar(const ScreensaverDef& def) {
        ScreensaverRegistry::Register(def);
    }
};

#define REGISTER_SCREENSAVER(...) \
    static ::ScreensaverRegistrar s_auto_reg_screensaver_##__COUNTER__(ScreensaverDef{ __VA_ARGS__ });
