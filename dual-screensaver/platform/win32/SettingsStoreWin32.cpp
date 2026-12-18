#include "SettingsStore.h"
#include <windows.h>
#include <cstring>

namespace {

const wchar_t* const REG_PATH = L"Software\\DualSaver";

class RegistryStore final : public SettingsStore {
public:
    explicit RegistryStore(HKEY key) : key(key) {}
    ~RegistryStore() override { RegCloseKey(key); }

    bool Read32(const wchar_t* name, uint32_t& value) override {
        DWORD size = sizeof(value);
        return RegQueryValueExW(key, name, NULL, NULL, reinterpret_cast<LPBYTE>(&value), &size) == ERROR_SUCCESS;
    }

    bool Read64(const wchar_t* name, uint64_t& value) override {
        DWORD type = 0;
        DWORD size = sizeof(uint64_t);
        uint64_t raw = 0;
        if (RegQueryValueExW(key, name, NULL, &type, reinterpret_cast<LPBYTE>(&raw), &size) != ERROR_SUCCESS) return false;
        value = type == REG_DWORD ? static_cast<uint32_t>(raw) : raw;
        return true;
    }

    void Write32(const wchar_t* name, uint32_t value) override {
        RegSetValueExW(key, name, 0, REG_DWORD, reinterpret_cast<const BYTE*>(&value), sizeof(value));
    }

    void Write64(const wchar_t* name, uint64_t value) override {
        RegSetValueExW(key, name, 0, REG_QWORD, reinterpret_cast<const BYTE*>(&value), sizeof(value));
    }

    bool ReadFloat(const wchar_t* name, float& value) override {
        uint32_t bits = 0;
        if (!Read32(name, bits)) return false;
        std::memcpy(&value, &bits, sizeof(value));
        return true;
    }

    void WriteFloat(const wchar_t* name, float value) override {
        uint32_t bits = 0;
        std::memcpy(&bits, &value, sizeof(value));
        Write32(name, bits);
    }

private:
    HKEY key;
};

} // namespace

std::unique_ptr<SettingsStore> OpenSettingsStore(bool forWriting) {
    HKEY key = NULL;
    const LSTATUS status = forWriting
        ? RegCreateKeyExW(HKEY_CURRENT_USER, REG_PATH, 0, NULL, 0, KEY_WRITE, NULL, &key, NULL)
        : RegOpenKeyExW(HKEY_CURRENT_USER, REG_PATH, 0, KEY_READ, &key);
    if (status != ERROR_SUCCESS) return nullptr;
    return std::make_unique<RegistryStore>(key);
}
