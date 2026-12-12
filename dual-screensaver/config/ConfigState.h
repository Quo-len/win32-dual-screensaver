#pragma once
// Shared state and helpers of the Win32 settings window (ConfigUI.h is its public entry point).
#include "framework.h"
#include "ScreensaverRegistry.h"
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

struct HostScreen;
namespace Gdiplus { class Graphics; }

namespace config {

// ---------------------------------------------------------------------------
// Screensaver catalog: sidebar grouping and descriptions (ConfigModel.cpp)
// ---------------------------------------------------------------------------

enum Category { CatSimulations, CatMath, CatArcade, CatRetro, CatLegacy, CatCount };

extern const wchar_t* const kCategoryNames[CatCount];

struct SaverInfo {
    const char* code;
    Category category;
    const wchar_t* description;
};

const SaverInfo* FindSaverInfo(const ScreensaverDef& def);

// Follows the Windows app light/dark mode and accent color.
struct Theme {
    bool dark = false;
    COLORREF bg, sidebar, card, hover, selected, border, text, muted, subtle, rail, accent, accentHover, onAccent;
};

// ---------------------------------------------------------------------------
// Setting values and the snapshot used for Cancel (ConfigModel.cpp)
// ---------------------------------------------------------------------------

double GetValue(const SettingItem& item);
void SetValue(const SettingItem& item, double v);
std::wstring FormatValue(const SettingItem& item);
std::wstring FormatDisplayValue(const SettingItem& item);
std::wstring DisplayLabel(const SettingItem& item);
double StepOf(const SettingItem& item);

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

// ---------------------------------------------------------------------------
// Window state
// ---------------------------------------------------------------------------

enum class HitKind {
    None, ListRow, ListCheck, PoolAll, PoolNone, PoolSwitch, AssignPrimary, AssignSecondary,
    ResetDefaults, Slider, ValueBox, BoolSwitch, Randomize, Cancel, Save
};

struct Hit {
    RECT rc = {};
    HitKind kind = HitKind::None;
    int index = -1;
    bool operator==(const Hit& o) const { return kind == o.kind && index == o.index; }
};

struct ListRow {
    bool isHeader = false;
    int category = 0;
    int id = -1;
    int y = 0;
    int h = 0;
};

struct Fonts {
    HFONT title = nullptr, section = nullptr, body = nullptr, bodySemi = nullptr, note = nullptr, caps = nullptr;
    void Destroy() {
        for (HFONT f : { title, section, body, bodySemi, note, caps }) if (f) DeleteObject(f);
        *this = Fonts();
    }
};

constexpr UINT_PTR kPreviewTimer = 1;
constexpr UINT kMsgEditDone = WM_APP + 1;

constexpr int kClientW = 1020;
constexpr int kClientH = 700;
constexpr int kSidebarW = 300;
constexpr int kFooterH = 68;
constexpr int kListTop = 76;
constexpr int kRowH = 36;
constexpr int kCategoryH = 34;
constexpr int kPad = 32;

struct ConfigState {
    HWND hwnd = nullptr;
    float scale = 1.0f;
    Theme theme;
    Fonts fonts;
    HBRUSH editBrush = nullptr;

    std::vector<ListRow> rows;
    int listContentH = 0;
    int listScroll = 0;
    int selected = 0;

    int detailScroll = 0;
    int detailContentH = 0;

    std::vector<Hit> hits;
    Hit hover;
    Hit pressed;
    int dragItem = -1;
    int activeSlider = -1;
    bool trackingLeave = false;

    HWND edit = nullptr;
    int editItem = -1;
    bool closingEdit = false;

    Snapshot saved;

    // Back buffer for flicker-free painting
    HDC backDC = nullptr;
    HBITMAP backBmp = nullptr;
    HGDIOBJ backOld = nullptr;
    int backW = 0, backH = 0;

    // Live preview of the selected screensaver
    HostScreen* preview = nullptr;
    int previewMode = -1;
    HDC pvDC = nullptr;
    HBITMAP pvBmp = nullptr;
    HGDIOBJ pvOld = nullptr;
    int pvW = 0, pvH = 0;
    RECT pvRect = {};
    LARGE_INTEGER pvLast = {};

    int S(float v) const { return static_cast<int>(std::lround(v * scale)); }

    Gdiplus::Graphics* g = nullptr;
};

inline int ClientWidth(HWND hwnd) { RECT rc; GetClientRect(hwnd, &rc); return rc.right; }
inline int ClientHeight(HWND hwnd) { RECT rc; GetClientRect(hwnd, &rc); return rc.bottom; }

// Fonts, theme and layout (ConfigModel.cpp)
void CreateFonts(ConfigState& st);
void ApplyTheme(ConfigState& st);
void BuildRows(ConfigState& st);
int ListViewportH(const ConfigState& st);
int DetailViewportH(const ConfigState& st);
void ClampScroll(ConfigState& st);

// Live preview (ConfigPreview.cpp)
void DestroyPreviewSurface(ConfigState& st);
void DestroyPreviewData(ConfigState& st);
void RestartPreview(ConfigState& st);
void RenderPreviewFrame(ConfigState& st);
void PresentPreview(ConfigState& st);

// Drawing primitives and controls; they paint through st.g (ConfigWidgets.cpp)
void FillRound(ConfigState& st, const RECT& rc, float r, COLORREF c, BYTE alpha = 255);
void StrokeRound(ConfigState& st, const RECT& rc, float r, COLORREF c, float width = 1.0f);
void FillRectSolid(HDC dc, const RECT& rc, COLORREF c);
void DrawTextIn(ConfigState& st, HDC dc, const std::wstring& s, RECT rc, HFONT font, COLORREF color, UINT format);
int MeasureWrapped(HDC dc, const std::wstring& s, int width, HFONT font);
int MeasureWidth(HDC dc, const std::wstring& s, HFONT font);
void AddHit(ConfigState& st, const RECT& rc, HitKind kind, int index, const RECT& clip);
bool IsHover(const ConfigState& st, HitKind kind, int index = -1);
void DrawSwitch(ConfigState& st, const RECT& rc, bool on, bool hover, bool enabled);
void DrawCheckbox(ConfigState& st, const RECT& rc, bool on, bool hover);
void DrawButton(ConfigState& st, HDC dc, const RECT& rc, const std::wstring& label, bool accent, bool hover, bool enabled);
void DrawSlider(ConfigState& st, const RECT& track, double fraction, bool hover, bool dragging);

// Paints the whole window and records clickable regions in st.hits (ConfigPaint.cpp)
void Paint(ConfigState& st, HDC target);

} // namespace config
