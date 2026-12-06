#pragma once
#include <cstdint>
#include <filesystem>
#include <memory>

// Persistent key/value settings. Values are raw 32- or 64-bit patterns; floats are stored as
// their bits, exactly as the Windows registry has always held them.
class SettingsStore {
public:
    virtual ~SettingsStore() = default;
    // False when the key is missing; `value` is then left unchanged.
    virtual bool Read32(const wchar_t* key, uint32_t& value) = 0;
    // Also accepts a value that was stored with Write32.
    virtual bool Read64(const wchar_t* key, uint64_t& value) = 0;
    virtual void Write32(const wchar_t* key, uint32_t value) = 0;
    virtual void Write64(const wchar_t* key, uint64_t value) = 0;
};

// The platform's settings store, or nullptr when it cannot be opened.
// Windows: HKCU\Software\DualSaver.
std::unique_ptr<SettingsStore> OpenSettingsStore(bool forWriting);

// Settings kept as "Key=value" lines in a text file, written back when the store is destroyed.
std::unique_ptr<SettingsStore> OpenIniSettingsStore(const std::filesystem::path& file);
