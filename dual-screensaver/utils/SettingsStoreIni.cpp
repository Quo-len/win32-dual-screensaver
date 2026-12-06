#include "SettingsStore.h"
#include <fstream>
#include <map>
#include <string>
#include <system_error>

namespace {

// Setting keys are ASCII.
std::string Narrow(const wchar_t* key) {
    std::string out;
    for (; *key; ++key) out += static_cast<char>(*key < 0x80 ? *key : '?');
    return out;
}

class IniStore final : public SettingsStore {
public:
    explicit IniStore(std::filesystem::path file) : path(std::move(file)) {
        std::ifstream in(path);
        std::string line;
        while (std::getline(in, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            const size_t eq = line.find('=');
            if (eq == std::string::npos || eq == 0 || line[0] == '#' || line[0] == ';') continue;
            try {
                values[line.substr(0, eq)] = std::stoull(line.substr(eq + 1));
            } catch (const std::exception&) {
                // Skip malformed values.
            }
        }
    }

    ~IniStore() override {
        if (!dirty) return;
        std::error_code ec;
        if (path.has_parent_path()) std::filesystem::create_directories(path.parent_path(), ec);
        std::ofstream out(path, std::ios::trunc);
        for (const auto& [key, value] : values) out << key << '=' << value << '\n';
    }

    bool Read32(const wchar_t* key, uint32_t& value) override {
        const auto it = values.find(Narrow(key));
        if (it == values.end()) return false;
        value = static_cast<uint32_t>(it->second);
        return true;
    }

    bool Read64(const wchar_t* key, uint64_t& value) override {
        const auto it = values.find(Narrow(key));
        if (it == values.end()) return false;
        value = it->second;
        return true;
    }

    void Write32(const wchar_t* key, uint32_t value) override { Write64(key, value); }

    void Write64(const wchar_t* key, uint64_t value) override {
        values[Narrow(key)] = value;
        dirty = true;
    }

private:
    std::filesystem::path path;
    std::map<std::string, uint64_t> values;
    bool dirty = false;
};

} // namespace

std::unique_ptr<SettingsStore> OpenIniSettingsStore(const std::filesystem::path& file) {
    return std::make_unique<IniStore>(file);
}
