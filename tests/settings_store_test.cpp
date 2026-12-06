// Round-trips values through the INI settings store used on Linux and macOS.
#include "SettingsStore.h"
#include <cstdio>
#include <cstring>
#include <filesystem>

static int failures = 0;

static void Check(bool ok, const char* what) {
    if (!ok) {
        std::printf("FAIL: %s\n", what);
        ++failures;
    }
}

int main() {
    const std::filesystem::path file = std::filesystem::temp_directory_path() / "dualsaver_settings_test" / "settings.ini";
    std::filesystem::remove_all(file.parent_path());

    const float speed = 2.75f;
    uint32_t speedBits = 0;
    std::memcpy(&speedBits, &speed, sizeof(speed));
    {
        auto store = OpenIniSettingsStore(file);
        uint32_t v = 7;
        Check(!store->Read32(L"Missing", v) && v == 7, "missing key leaves value unchanged");
        store->Write32(L"ModePrimary", 43);
        store->Write32(L"Speed", speedBits);
        store->Write64(L"RandomPool", 0xFFFFFFFFFFFFFFFFULL);
    }
    {
        auto store = OpenIniSettingsStore(file);
        uint32_t mode = 0, bits = 0;
        uint64_t pool = 0, mode64 = 0;
        Check(store->Read32(L"ModePrimary", mode) && mode == 43, "32-bit value round-trips");
        Check(store->Read32(L"Speed", bits) && bits == speedBits, "float bits round-trip");
        Check(store->Read64(L"RandomPool", pool) && pool == 0xFFFFFFFFFFFFFFFFULL, "64-bit value round-trips");
        Check(store->Read64(L"ModePrimary", mode64) && mode64 == 43, "64-bit read of a 32-bit value");
    }
    std::filesystem::remove_all(file.parent_path());

    if (failures == 0) std::printf("settings store: all checks passed\n");
    return failures == 0 ? 0 : 1;
}
