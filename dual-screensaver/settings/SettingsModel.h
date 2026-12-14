#pragma once
// What both settings windows (Win32 config/ and the SDL one) show and edit: the saver catalog
// with its sidebar groups, setting value helpers, and the snapshot behind Cancel.
#include "ScreensaverRegistry.h"
#include <cstdint>
#include <string>
#include <vector>

namespace config {

enum Category { CatSimulations, CatMath, CatArcade, CatRetro, CatLegacy, CatCount };

extern const wchar_t* const kCategoryNames[CatCount];

struct SaverInfo {
    const char* code;
    Category category;
    const wchar_t* description;
};

const SaverInfo* FindSaverInfo(const ScreensaverDef& def);

// Sidebar group of a saver; savers missing from the catalog count as retro.
Category CategoryOf(const ScreensaverDef& def);

// One line of the sidebar list: a category header or a saver, `h` pixels tall at `y`.
struct ListRow {
    bool isHeader = false;
    int category = 0;
    int id = -1;
    int y = 0;
    int h = 0;
};

// Fills the sidebar list, savers grouped by category under a header each; returns its height.
int BuildSaverRows(std::vector<ListRow>& rows, int headerH, int rowH);

double GetValue(const SettingItem& item);
void SetValue(const SettingItem& item, double v);
std::wstring FormatValue(const SettingItem& item);
std::wstring FormatDisplayValue(const SettingItem& item);
std::wstring DisplayLabel(const SettingItem& item);
double StepOf(const SettingItem& item);

// Every editable value at one moment: restored on Cancel, compared for "Unsaved changes".
struct Snapshot {
    int primary = 0;
    int secondary = 0;
    int randomMode = 0;
    uint64_t pool = 0;
    std::vector<double> values;

    static Snapshot Capture();
    void Restore() const;
    bool Matches(const Snapshot& o) const;
};

} // namespace config
