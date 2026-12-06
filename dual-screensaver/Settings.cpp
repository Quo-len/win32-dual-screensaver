#include "Settings.h"
#include "ScreensaverRegistry.h"
#include "utils/SettingsStore.h"
#include <cstring>

constexpr int DEFAULT_MODEPRIMARY = 11;
constexpr int DEFAULT_MODESECONDARY = 1;
constexpr int DEFAULT_RANDOMMODE = 0;
constexpr uint64_t DEFAULT_RANDOM_POOL = 0xFFFFFFFFFFFFFFFFULL;

int g_ModePrimary = DEFAULT_MODEPRIMARY;
int g_ModeSecondary = DEFAULT_MODESECONDARY;
int g_RandomMode = DEFAULT_RANDOMMODE;
uint64_t g_RandomPool = DEFAULT_RANDOM_POOL;

static void ReadInt(SettingsStore& store, const wchar_t* key, int& value) {
    uint32_t raw = 0;
    if (store.Read32(key, raw)) value = static_cast<int>(raw);
}

void LoadSettings()
{
    const std::unique_ptr<SettingsStore> store = OpenSettingsStore(false);
    if (!store) return;

    ReadInt(*store, L"ModePrimary", g_ModePrimary);
    ReadInt(*store, L"ModeSecondary", g_ModeSecondary);
    ReadInt(*store, L"RandomMode", g_RandomMode);
    if (!store->Read64(L"RandomPool", g_RandomPool)) g_RandomPool = DEFAULT_RANDOM_POOL;

    // Per-screensaver settings; floats are stored as their bit pattern.
    for (const auto& def : ScreensaverRegistry::GetAll()) {
        for (const auto& item : def.settings) {
            uint32_t raw = 0;
            if (!store->Read32(item.key, raw)) continue;
            if (item.type == SettingType::Int) {
                *static_cast<int*>(item.valPtr) = static_cast<int>(raw);
            } else if (item.type == SettingType::Float) {
                std::memcpy(item.valPtr, &raw, sizeof(float));
            } else if (item.type == SettingType::Bool) {
                *static_cast<bool*>(item.valPtr) = raw != 0;
            }
        }
    }
}

void SaveSettings()
{
    const std::unique_ptr<SettingsStore> store = OpenSettingsStore(true);
    if (!store) return;

    store->Write32(L"ModePrimary", static_cast<uint32_t>(g_ModePrimary));
    store->Write32(L"ModeSecondary", static_cast<uint32_t>(g_ModeSecondary));
    store->Write32(L"RandomMode", static_cast<uint32_t>(g_RandomMode));
    store->Write64(L"RandomPool", g_RandomPool);

    for (const auto& def : ScreensaverRegistry::GetAll()) {
        for (const auto& item : def.settings) {
            uint32_t raw = 0;
            if (item.type == SettingType::Int) {
                raw = static_cast<uint32_t>(*static_cast<const int*>(item.valPtr));
            } else if (item.type == SettingType::Float) {
                std::memcpy(&raw, item.valPtr, sizeof(float));
            } else if (item.type == SettingType::Bool) {
                raw = *static_cast<const bool*>(item.valPtr) ? 1u : 0u;
            }
            store->Write32(item.key, raw);
        }
    }
}
