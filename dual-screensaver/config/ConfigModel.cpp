#include "ConfigState.h"
#include <dwmapi.h>
#include <cwchar>

namespace config {

// ---------------------------------------------------------------------------
// Theme
// ---------------------------------------------------------------------------

namespace {

bool ReadDword(const wchar_t* key, const wchar_t* value, DWORD& out) {
    DWORD size = sizeof(out);
    return RegGetValueW(HKEY_CURRENT_USER, key, value, RRF_RT_REG_DWORD, nullptr, &out, &size) == ERROR_SUCCESS;
}

COLORREF Mix(COLORREF a, COLORREF b, float t) {
    auto lerp = [t](int x, int y) { return static_cast<BYTE>(x + (y - x) * t + 0.5f); };
    return RGB(lerp(GetRValue(a), GetRValue(b)), lerp(GetGValue(a), GetGValue(b)), lerp(GetBValue(a), GetBValue(b)));
}

Theme LoadTheme() {
    Theme t;
    DWORD light = 1;
    ReadDword(L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", L"AppsUseLightTheme", light);
    t.dark = (light == 0);

    // AccentPalette holds 8 RGBA shades; Windows uses a lighter shade on dark and a darker one on light
    BYTE palette[32];
    DWORD size = sizeof(palette);
    bool havePalette = RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Accent",
        L"AccentPalette", RRF_RT_REG_BINARY, nullptr, palette, &size) == ERROR_SUCCESS && size == sizeof(palette);
    if (havePalette) {
        int shade = t.dark ? 1 : 4;
        t.accent = RGB(palette[shade * 4], palette[shade * 4 + 1], palette[shade * 4 + 2]);
    }
    else {
        t.accent = t.dark ? RGB(96, 205, 255) : RGB(0, 95, 184);
    }

    if (t.dark) {
        t.bg = RGB(32, 32, 32);
        t.sidebar = RGB(26, 26, 26);
        t.card = RGB(43, 43, 43);
        t.hover = RGB(50, 50, 50);
        t.selected = RGB(45, 45, 45);
        t.border = RGB(56, 56, 56);
        t.text = RGB(255, 255, 255);
        t.muted = RGB(200, 200, 200);
        t.subtle = RGB(150, 150, 150);
        t.rail = RGB(110, 110, 110);
        t.accentHover = Mix(t.accent, RGB(0, 0, 0), 0.1f);
    }
    else {
        t.bg = RGB(249, 249, 249);
        t.sidebar = RGB(240, 240, 240);
        t.card = RGB(255, 255, 255);
        t.hover = RGB(234, 234, 234);
        t.selected = RGB(230, 230, 230);
        t.border = RGB(224, 224, 224);
        t.text = RGB(26, 26, 26);
        t.muted = RGB(90, 90, 90);
        t.subtle = RGB(135, 135, 135);
        t.rail = RGB(160, 160, 160);
        t.accentHover = Mix(t.accent, RGB(255, 255, 255), 0.1f);
    }
    float lum = (0.299f * GetRValue(t.accent) + 0.587f * GetGValue(t.accent) + 0.114f * GetBValue(t.accent)) / 255.0f;
    t.onAccent = lum > 0.55f ? RGB(0, 0, 0) : RGB(255, 255, 255);
    return t;
}

} // namespace

// ---------------------------------------------------------------------------
// Fonts, theme application and layout data
// ---------------------------------------------------------------------------

namespace {

int CALLBACK FontFoundProc(const LOGFONTW*, const TEXTMETRICW*, DWORD, LPARAM found) {
    *reinterpret_cast<bool*>(found) = true;
    return 0;
}

bool FontInstalled(const wchar_t* face) {
    LOGFONTW lf = {};
    lf.lfCharSet = DEFAULT_CHARSET;
    wcscpy_s(lf.lfFaceName, face);
    bool found = false;
    HDC dc = GetDC(nullptr);
    EnumFontFamiliesExW(dc, &lf, FontFoundProc, reinterpret_cast<LPARAM>(&found), 0);
    ReleaseDC(nullptr, dc);
    return found;
}

HFONT MakeFont(const wchar_t* face, int px, int weight) {
    return CreateFontW(-px, 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
        CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, face);
}

} // namespace

void CreateFonts(ConfigState& st) {
    st.fonts.Destroy();
    static const bool variable = FontInstalled(L"Segoe UI Variable Text");
    const wchar_t* text = variable ? L"Segoe UI Variable Text" : L"Segoe UI";
    const wchar_t* display = variable ? L"Segoe UI Variable Display" : L"Segoe UI";
    st.fonts.title = MakeFont(display, st.S(28), FW_SEMIBOLD);
    st.fonts.section = MakeFont(display, st.S(18), FW_SEMIBOLD);
    st.fonts.body = MakeFont(text, st.S(14), FW_NORMAL);
    st.fonts.bodySemi = MakeFont(text, st.S(14), FW_SEMIBOLD);
    st.fonts.note = MakeFont(text, st.S(12), FW_NORMAL);
    st.fonts.caps = MakeFont(text, st.S(11), FW_SEMIBOLD);
}

void ApplyTheme(ConfigState& st) {
    st.theme = LoadTheme();
    BOOL dark = st.theme.dark ? TRUE : FALSE;
    DwmSetWindowAttribute(st.hwnd, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof(dark));
    COLORREF caption = st.theme.sidebar;
    DwmSetWindowAttribute(st.hwnd, 35 /* DWMWA_CAPTION_COLOR */, &caption, sizeof(caption));
    if (st.editBrush) DeleteObject(st.editBrush);
    st.editBrush = CreateSolidBrush(st.theme.bg);
}

void BuildRows(ConfigState& st) {
    st.rows.clear();
    int y = 0;
    const int count = ScreensaverRegistry::GetCount();
    for (int cat = 0; cat < CatCount; ++cat) {
        bool headerAdded = false;
        for (int id = 0; id < count; ++id) {
            const auto* def = ScreensaverRegistry::GetById(id);
            if (!def) continue;
            if (CategoryOf(*def) != cat) continue;
            if (!headerAdded) {
                st.rows.push_back({ true, cat, -1, y, st.S(kCategoryH) });
                y += st.S(kCategoryH);
                headerAdded = true;
            }
            st.rows.push_back({ false, cat, id, y, st.S(kRowH) });
            y += st.S(kRowH);
        }
    }
    st.listContentH = y + st.S(12);
}

int ListViewportH(const ConfigState& st) {
    return ClientHeight(st.hwnd) - st.S(kFooterH) - st.S(kListTop);
}

int DetailViewportH(const ConfigState& st) {
    return ClientHeight(st.hwnd) - st.S(kFooterH);
}

void ClampScroll(ConfigState& st) {
    int maxList = st.listContentH - ListViewportH(st);
    if (st.listScroll > maxList) st.listScroll = maxList;
    if (st.listScroll < 0) st.listScroll = 0;
    int maxDetail = st.detailContentH - DetailViewportH(st);
    if (st.detailScroll > maxDetail) st.detailScroll = maxDetail;
    if (st.detailScroll < 0) st.detailScroll = 0;
}

} // namespace config
