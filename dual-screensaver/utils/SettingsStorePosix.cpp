#include "SettingsStore.h"
#include <cstdlib>

// Linux: $XDG_CONFIG_HOME/dualsaver/settings.ini (default ~/.config/dualsaver/settings.ini).
// macOS: ~/Library/Application Support/DualSaver/settings.ini.
static std::filesystem::path SettingsFile() {
    const char* home = std::getenv("HOME");
    const std::filesystem::path homeDir = home ? home : ".";
#ifdef __APPLE__
    return homeDir / "Library" / "Application Support" / "DualSaver" / "settings.ini";
#else
    const char* xdg = std::getenv("XDG_CONFIG_HOME");
    const std::filesystem::path configDir = (xdg && *xdg) ? std::filesystem::path(xdg) : homeDir / ".config";
    return configDir / "dualsaver" / "settings.ini";
#endif
}

std::unique_ptr<SettingsStore> OpenSettingsStore(bool forWriting) {
    const std::filesystem::path file = SettingsFile();
    if (!forWriting && !std::filesystem::exists(file)) return nullptr;
    return OpenIniSettingsStore(file);
}
