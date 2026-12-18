#include "ScreensaverRegistry.h"
#include "ScreenData.h"
#include <algorithm>
#include <cctype>
#include <cstring>

const wchar_t* g_modeNames[64] = { nullptr };
int g_numScreensavers = 0;

namespace ScreensaverRegistry {

static std::vector<ScreensaverDef>& GetInternalRegistry() {
    static std::vector<ScreensaverDef> registry;
    return registry;
}

void Register(const ScreensaverDef& def) {
    auto& list = GetInternalRegistry();
    list.push_back(def);
    if (def.id >= 0 && def.id < 64) {
        g_modeNames[def.id] = def.name;
    }
    if (def.id + 1 > g_numScreensavers) {
        g_numScreensavers = def.id + 1;
    }
}

const std::vector<ScreensaverDef>& GetAll() {
    auto& list = GetInternalRegistry();
    static size_t lastSortedCount = 0;
    if (list.size() != lastSortedCount) {
        std::sort(list.begin(), list.end(), [](const ScreensaverDef& a, const ScreensaverDef& b) {
            return a.id < b.id;
        });
        lastSortedCount = list.size();
    }
    return list;
}

int GetCount() {
    return (int)GetAll().size();
}

const ScreensaverDef* GetById(int id) {
    const auto& list = GetAll();
    for (const auto& item : list) {
        if (item.id == id) return &item;
    }
    return nullptr;
}

const ScreensaverDef* FindByAlias(const wchar_t* alias) {
    if (!alias || !alias[0]) return nullptr;
    // Aliases are ASCII, so anything else cannot match.
    char buffer[128];
    size_t len = 0;
    for (; alias[len]; ++len) {
        if (len + 1 >= sizeof(buffer) || alias[len] > 0x7F) return nullptr;
        buffer[len] = static_cast<char>(alias[len]);
    }
    buffer[len] = '\0';
    return FindByAlias(buffer);
}

static bool EqualsIgnoreCase(const char* a, const char* b) {
    for (; *a && *b; ++a, ++b) {
        if (std::tolower(static_cast<unsigned char>(*a)) != std::tolower(static_cast<unsigned char>(*b))) return false;
    }
    return *a == *b;
}

const ScreensaverDef* FindByAlias(const char* alias) {
    if (!alias || !alias[0]) return nullptr;
    const auto& list = GetAll();
    for (const auto& item : list) {
        if (EqualsIgnoreCase(alias, item.codeName)) return &item;
        for (const auto& a : item.aliases) {
            if (EqualsIgnoreCase(alias, a.c_str())) return &item;
        }
    }
    return nullptr;
}

void Execute(int id, const RenderContext& ctx) {
    const auto* def = GetById(id);
    if (def && def->render) {
        def->render(ctx);
    }
}

void KeyChangedArea(OverlayKey key, const Frame& frame, ScreenData& data) {
    if (data.dirtyAll || data.fullRedraw) {
        KeyOutBlack(frame, frame.Bounds(), key);
        return;
    }
    for (IRect& r : data.dirtyRects) {
        if (key == OverlayKey::Outline) r = IntersectRects({ r.left - 1, r.top - 1, r.right + 1, r.bottom + 1 }, frame.Bounds());
        KeyOutBlack(frame, r, key);
    }
}

void KeyOptionalTransparency(const ScreensaverDef* def, const Frame& frame, ScreenData& data) {
    if (def && !def->transparent && def->IsTransparent()) KeyChangedArea(def->overlayKey, frame, data);
}

} // namespace ScreensaverRegistry

