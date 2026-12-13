#include "SettingsStore.h"
#include <cstring>
#include <fstream>
#include <locale>
#include <map>
#include <sstream>
#include <string>
#include <system_error>

namespace {

// Setting keys are ASCII.
std::string Narrow(const wchar_t* key) {
    std::string out;
    for (; *key; ++key) out += static_cast<char>(*key < 0x80 ? *key : '?');
    return out;
}

// Whole numbers only: digits, nothing else.
bool ParseUnsigned(const std::string& text, uint64_t& value) {
    if (text.empty() || text.find_first_not_of("0123456789") != std::string::npos) return false;
    try {
        value = std::stoull(text);
        return true;
    } catch (const std::exception&) {
        return false;
    }
}

// Decimal text in the "C" locale, whatever locale the process runs in.
bool ParseDecimal(const std::string& text, float& value) {
    std::istringstream in(text);
    in.imbue(std::locale::classic());
    float v = 0.0f;
    if (!(in >> v) || !(in >> std::ws).eof()) return false;
    value = v;
    return true;
}

// Shortest decimal text that reads back as exactly `value`, always with a decimal point so
// it is never mistaken for the bit patterns older versions wrote.
std::string FormatDecimal(float value) {
    std::string text;
    for (int precision = 1; precision <= 9; ++precision) {
        std::ostringstream out;
        out.imbue(std::locale::classic());
        out.precision(precision);
        out << value;
        text = out.str();
        float back = 0.0f;
        if (ParseDecimal(text, back) && back == value) break;
    }
    if (text.find_first_of(".eEni") == std::string::npos) text += ".0";
    return text;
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
            values[line.substr(0, eq)] = line.substr(eq + 1);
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
        uint64_t v = 0;
        if (!Read64(key, v)) return false;
        value = static_cast<uint32_t>(v);
        return true;
    }

    bool Read64(const wchar_t* key, uint64_t& value) override {
        const std::string* text = Find(key);
        return text && ParseUnsigned(*text, value);
    }

    void Write32(const wchar_t* key, uint32_t value) override { Write64(key, value); }

    void Write64(const wchar_t* key, uint64_t value) override { Set(key, std::to_string(value)); }

    // Reads "1.5", and also the bit patterns older versions stored (StarSpeed=1065353216 is
    // 1.0). A whole number below 2^24 is taken as typed by hand: as bits it would be a
    // denormal near zero, which no setting ever held.
    bool ReadFloat(const wchar_t* key, float& value) override {
        const std::string* text = Find(key);
        if (!text) return false;
        uint64_t whole = 0;
        if (ParseUnsigned(*text, whole) && whole >= (1u << 24) && whole <= 0xFFFFFFFFu) {
            const uint32_t bits = static_cast<uint32_t>(whole);
            std::memcpy(&value, &bits, sizeof(value));
            return true;
        }
        return ParseDecimal(*text, value);
    }

    void WriteFloat(const wchar_t* key, float value) override { Set(key, FormatDecimal(value)); }

private:
    const std::string* Find(const wchar_t* key) const {
        const auto it = values.find(Narrow(key));
        return it == values.end() ? nullptr : &it->second;
    }

    void Set(const wchar_t* key, std::string value) {
        values[Narrow(key)] = std::move(value);
        dirty = true;
    }

    std::filesystem::path path;
    std::map<std::string, std::string> values;
    bool dirty = false;
};

} // namespace

std::unique_ptr<SettingsStore> OpenIniSettingsStore(const std::filesystem::path& file) {
    return std::make_unique<IniStore>(file);
}
