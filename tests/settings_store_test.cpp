// Round-trips values through the INI settings store used on Linux and macOS.
#include "SettingsStore.h"
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

static int failures = 0;

static void Check(bool ok, const char* what) {
    if (!ok) {
        std::printf("FAIL: %s\n", what);
        ++failures;
    }
}

static std::string ReadFile(const std::filesystem::path& file) {
    std::ifstream in(file);
    std::stringstream text;
    text << in.rdbuf();
    return text.str();
}

int main() {
    const std::filesystem::path file = std::filesystem::temp_directory_path() / "dualsaver_settings_test" / "settings.ini";
    std::filesystem::remove_all(file.parent_path());
    {
        auto store = OpenIniSettingsStore(file);
        uint32_t v = 7;
        Check(!store->Read32(L"Missing", v) && v == 7, "missing key leaves value unchanged");
        store->Write32(L"ModePrimary", 43);
        store->Write64(L"RandomPool", 0xFFFFFFFFFFFFFFFFULL);
        store->WriteFloat(L"Speed", 2.75f);
        store->WriteFloat(L"Tenth", 0.1f);
        store->WriteFloat(L"Whole", 3.0f);
        store->WriteFloat(L"Zero", 0.0f);
    }
    const std::string text = ReadFile(file);
    Check(text.find("Speed=2.75\n") != std::string::npos, "floats are written as decimals");
    Check(text.find("Tenth=0.1\n") != std::string::npos, "floats use the shortest exact decimal");
    Check(text.find("Whole=3.0\n") != std::string::npos, "whole floats keep a decimal point");
    Check(text.find("Zero=0.0\n") != std::string::npos, "zero is written as 0.0");
    {
        auto store = OpenIniSettingsStore(file);
        uint32_t mode = 0;
        uint64_t pool = 0, mode64 = 0;
        float speed = 0, tenth = 0, whole = 0;
        Check(store->Read32(L"ModePrimary", mode) && mode == 43, "32-bit value round-trips");
        Check(store->Read64(L"RandomPool", pool) && pool == 0xFFFFFFFFFFFFFFFFULL, "64-bit value round-trips");
        Check(store->Read64(L"ModePrimary", mode64) && mode64 == 43, "64-bit read of a 32-bit value");
        Check(store->ReadFloat(L"Speed", speed) && speed == 2.75f, "float round-trips");
        Check(store->ReadFloat(L"Tenth", tenth) && tenth == 0.1f, "0.1 round-trips exactly");
        Check(store->ReadFloat(L"Whole", whole) && whole == 3.0f, "whole float round-trips");
        uint32_t asInt = 0;
        Check(!store->Read32(L"Speed", asInt), "a decimal is not read as an integer");
    }

    // Files written by older versions hold float bit patterns; people editing by hand type
    // plain numbers.
    {
        std::ofstream(file, std::ios::trunc) << "OldSpeed=1069547520\nOldZero=0\nTyped=2\nTypedDecimal=1.25\nJunk=fast\n";
        auto store = OpenIniSettingsStore(file);
        float oldSpeed = 0, oldZero = 9, typed = 0, typedDecimal = 0, junk = 7;
        Check(store->ReadFloat(L"OldSpeed", oldSpeed) && oldSpeed == 1.5f, "old bit pattern is read as its float");
        Check(store->ReadFloat(L"OldZero", oldZero) && oldZero == 0.0f, "old zero bits read as 0");
        Check(store->ReadFloat(L"Typed", typed) && typed == 2.0f, "hand-typed whole number is a number");
        Check(store->ReadFloat(L"TypedDecimal", typedDecimal) && typedDecimal == 1.25f, "hand-typed decimal");
        Check(!store->ReadFloat(L"Junk", junk) && junk == 7, "malformed value is ignored");
        store->WriteFloat(L"OldSpeed", oldSpeed);
    }
    Check(ReadFile(file).find("OldSpeed=1.5\n") != std::string::npos, "old values are rewritten as decimals");
    std::filesystem::remove_all(file.parent_path());

    if (failures == 0) std::printf("settings store: all checks passed\n");
    return failures == 0 ? 0 : 1;
}
