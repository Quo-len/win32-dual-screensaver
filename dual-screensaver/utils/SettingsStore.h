#pragma once
#include <cstdint>
#include <filesystem>
#include <memory>

// Persistent key/value settings: 32- and 64-bit integers, and floats. The Windows registry keeps
// a float's bits in a DWORD, as it always has; the INI file writes it as a decimal number.
class SettingsStore {
public:
    virtual ~SettingsStore() = default;
    // False when the key is missing; `value` is then left unchanged.
    virtual bool Read32(const wchar_t* key, uint32_t& value) = 0;
    // Also accepts a value that was stored with Write32.
    virtual bool Read64(const wchar_t* key, uint64_t& value) = 0;
    virtual void Write32(const wchar_t* key, uint32_t value) = 0;
    virtual void Write64(const wchar_t* key, uint64_t value) = 0;
    virtual bool ReadFloat(const wchar_t* key, float& value) = 0;
    virtual void WriteFloat(const wchar_t* key, float value) = 0;
};

// The platform's settings store, or nullptr when it cannot be opened.
// Windows: HKCU\Software\DualSaver.
std::unique_ptr<SettingsStore> OpenSettingsStore(bool forWriting);

// Settings kept as "Key=value" lines in a text file, written back when the store is destroyed.
std::unique_ptr<SettingsStore> OpenIniSettingsStore(const std::filesystem::path& file);
