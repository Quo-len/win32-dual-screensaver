#include "Settings.h"
#include "ScreensaverRegistry.h"
#include "utils/SettingsStore.h"
#include "utils/Random.h"
#include <algorithm>
#include <cmath>
#include <vector>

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

    for (const auto& def : ScreensaverRegistry::GetAll()) {
        for (const auto& item : def.settings) {
            if (item.type == SettingType::Float) {
                float v = 0.0f;
                if (store->ReadFloat(item.key, v)) {
                    if (!std::isfinite(v)) v = static_cast<float>(item.defVal);
                    v = std::clamp(v, static_cast<float>(item.minVal), static_cast<float>(item.maxVal));
                    *static_cast<float*>(item.valPtr) = v;
                }
                continue;
            }
            uint32_t raw = 0;
            if (!store->Read32(item.key, raw)) continue;
            if (item.type == SettingType::Int) {
                const int lo = static_cast<int>(item.minVal);
                const int hi = static_cast<int>(item.maxVal);
                *static_cast<int*>(item.valPtr) = std::clamp(static_cast<int>(raw), lo, hi);
            } else {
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
            if (item.type == SettingType::Float) {
                store->WriteFloat(item.key, *static_cast<const float*>(item.valPtr));
            } else if (item.type == SettingType::Int) {
                store->Write32(item.key, static_cast<uint32_t>(*static_cast<const int*>(item.valPtr)));
            } else {
                store->Write32(item.key, *static_cast<const bool*>(item.valPtr) ? 1u : 0u);
            }
        }
    }
}

uint64_t AllSaversMask()
{
    const int count = ScreensaverRegistry::GetCount();
    return count >= 64 ? ~0ULL : ((1ULL << count) - 1);
}

bool InRandomPool(int id)
{
    return id >= 0 && id < 64 && (g_RandomPool & (1ULL << id)) != 0;
}

void PickRandomModes()
{
    if (!g_RandomMode) return;
    std::vector<int> pool;
    const int count = ScreensaverRegistry::GetCount();
    for (int i = 0; i < count; ++i) {
        if (InRandomPool(i)) pool.push_back(i);
    }
    if (pool.empty()) {
        for (int i = 0; i < count; ++i) pool.push_back(i);
    }
    g_ModePrimary = pool[Rand() % pool.size()];
    g_ModeSecondary = pool[Rand() % pool.size()];
}
