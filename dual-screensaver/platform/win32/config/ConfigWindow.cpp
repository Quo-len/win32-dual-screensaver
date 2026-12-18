#include "ConfigUI.h"
#include "ConfigState.h"
#include "Settings.h"
#include "Resource.h"
#include <windowsx.h>
#include <commctrl.h>
#include <objidl.h>
#include <gdiplus.h>
#include <cwchar>
#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "gdiplus.lib")
#pragma comment(lib, "delayimp.lib")
#pragma comment(linker,"/manifestdependency:\"type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")

extern HINSTANCE hInst;

namespace config {
namespace {

ConfigState* GetState(HWND hwnd) {
    return reinterpret_cast<ConfigState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
}

// ---------------------------------------------------------------------------
// Interaction
// ---------------------------------------------------------------------------

Hit HitTest(const ConfigState& st, POINT pt) {
    for (const auto& h : st.hits) {
        if (PtInRect(&h.rc, pt)) return h;
    }
    return {};
}

void Redraw(ConfigState& st) {
    InvalidateRect(st.hwnd, nullptr, FALSE);
}

const SettingItem* SelectedItem(const ConfigState& st, int index) {
    const auto* def = ScreensaverRegistry::GetById(st.selected);
    if (!def || index < 0 || index >= static_cast<int>(def->settings.size())) return nullptr;
    return &def->settings[index];
}

void EndEdit(ConfigState& st, bool commit) {
    if (!st.edit || st.closingEdit) return;
    st.closingEdit = true;
    if (commit) {
        if (const SettingItem* item = SelectedItem(st, st.editItem)) {
            wchar_t buf[64] = {};
            GetWindowTextW(st.edit, buf, 64);
            wchar_t* end = nullptr;
            double v = wcstod(buf, &end);
            if (end != buf) {
                SetValue(*item, v);
                RestartPreview(st);
            }
        }
    }
    DestroyWindow(st.edit);
    st.edit = nullptr;
    st.editItem = -1;
    st.closingEdit = false;
    SetFocus(st.hwnd);
    Redraw(st);
}

LRESULT CALLBACK EditSubclassProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR, DWORD_PTR) {
    switch (msg) {
    case WM_GETDLGCODE:
        return DLGC_WANTALLKEYS | DefSubclassProc(hwnd, msg, wParam, lParam);
    case WM_KEYDOWN:
        if (wParam == VK_RETURN || wParam == VK_ESCAPE) {
            PostMessageW(GetParent(hwnd), kMsgEditDone, wParam == VK_RETURN ? 1 : 0, 0);
            return 0;
        }
        break;
    case WM_CHAR:
        if (wParam == VK_RETURN || wParam == VK_ESCAPE) return 0;
        break;
    case WM_KILLFOCUS:
        PostMessageW(GetParent(hwnd), kMsgEditDone, 1, 0);
        break;
    case WM_NCDESTROY:
        RemoveWindowSubclass(hwnd, EditSubclassProc, 0);
        break;
    default:
        break;
    }
    return DefSubclassProc(hwnd, msg, wParam, lParam);
}

void BeginEdit(ConfigState& st, const Hit& hit) {
    const SettingItem* item = SelectedItem(st, hit.index);
    if (!item) return;
    EndEdit(st, true);
    RECT rc = hit.rc;
    int textH = st.S(20);
    int top = (rc.top + rc.bottom - textH) / 2;
    st.edit = CreateWindowExW(0, L"EDIT", FormatValue(*item).c_str(), WS_CHILD | WS_VISIBLE | ES_CENTER | ES_AUTOHSCROLL,
        rc.left + st.S(6), top, rc.right - rc.left - st.S(12), textH, st.hwnd, nullptr, hInst, nullptr);
    st.editItem = hit.index;
    SendMessageW(st.edit, WM_SETFONT, reinterpret_cast<WPARAM>(st.fonts.body), TRUE);
    SetWindowSubclass(st.edit, EditSubclassProc, 0, 0);
    SetFocus(st.edit);
    SendMessageW(st.edit, EM_SETSEL, 0, -1);
    Redraw(st);
}

void SetSliderFromX(ConfigState& st, int index, int x) {
    const SettingItem* item = SelectedItem(st, index);
    if (!item) return;
    for (const auto& h : st.hits) {
        if (h.kind != HitKind::Slider || h.index != index) continue;
        int left = h.rc.left + st.S(10);
        int right = h.rc.right - st.S(10);
        if (right <= left) return;
        double fraction = static_cast<double>(x - left) / (right - left);
        if (fraction < 0) fraction = 0;
        if (fraction > 1) fraction = 1;
        SetValue(*item, item->minVal + fraction * (item->maxVal - item->minVal));
        Redraw(st);
        return;
    }
}

void Select(ConfigState& st, int id) {
    if (id == st.selected || id < 0) return;
    EndEdit(st, true);
    st.selected = id;
    st.detailScroll = 0;
    st.activeSlider = -1;
    RestartPreview(st);
    Redraw(st);
}

void EnsureSelectedVisible(ConfigState& st) {
    for (const auto& row : st.rows) {
        if (row.isHeader || row.id != st.selected) continue;
        int view = ListViewportH(st);
        if (row.y < st.listScroll || row.y + row.h > st.listScroll + view) st.listScroll = row.y - (view - row.h) / 2;
        ClampScroll(st);
        return;
    }
}

void MoveSelection(ConfigState& st, int direction) {
    int current = -1;
    for (int i = 0; i < static_cast<int>(st.rows.size()); ++i)
        if (!st.rows[i].isHeader && st.rows[i].id == st.selected) current = i;
    for (int i = current + direction; i >= 0 && i < static_cast<int>(st.rows.size()); i += direction) {
        if (!st.rows[i].isHeader) {
            Select(st, st.rows[i].id);
            EnsureSelectedVisible(st);
            return;
        }
    }
}

void ResetSelectedToDefaults(ConfigState& st) {
    const auto* def = ScreensaverRegistry::GetById(st.selected);
    if (!def) return;
    for (const auto& item : def->settings) SetValue(item, item.defVal);
    RestartPreview(st);
}

void FinishAndClose(ConfigState& st, bool save) {
    EndEdit(st, true);
    if (save) SaveSettings();
    else st.saved.Restore();
    st.saved = Snapshot::Capture();
    DestroyWindow(st.hwnd);
}

void Activate(ConfigState& st, const Hit& hit) {
    switch (hit.kind) {
    case HitKind::PoolAll:
        g_RandomPool = AllSaversMask();
        break;
    case HitKind::PoolNone:
        g_RandomPool = 0;
        break;
    case HitKind::AssignPrimary:
        g_ModePrimary = st.selected;
        break;
    case HitKind::AssignSecondary:
        g_ModeSecondary = st.selected;
        break;
    case HitKind::ResetDefaults:
        ResetSelectedToDefaults(st);
        break;
    case HitKind::Cancel:
        FinishAndClose(st, false);
        return;
    case HitKind::Save:
        FinishAndClose(st, true);
        return;
    default:
        return;
    }
    Redraw(st);
}

void OnMouseDown(ConfigState& st, POINT pt) {
    if (st.edit) EndEdit(st, true);
    SetFocus(st.hwnd);
    Hit hit = HitTest(st, pt);
    st.pressed = hit;
    switch (hit.kind) {
    case HitKind::ListRow:
        Select(st, hit.index);
        break;
    case HitKind::ListCheck:
        g_RandomPool ^= (1ULL << hit.index);
        Redraw(st);
        break;
    case HitKind::PoolSwitch:
        g_RandomPool ^= (1ULL << st.selected);
        Redraw(st);
        break;
    case HitKind::Randomize:
        g_RandomMode = g_RandomMode ? 0 : 1;
        Redraw(st);
        break;
    case HitKind::BoolSwitch:
        if (const SettingItem* item = SelectedItem(st, hit.index)) {
            SetValue(*item, GetValue(*item) != 0.0 ? 0.0 : 1.0);
            RestartPreview(st);
            Redraw(st);
        }
        break;
    case HitKind::Slider:
        st.dragItem = hit.index;
        st.activeSlider = hit.index;
        SetCapture(st.hwnd);
        SetSliderFromX(st, hit.index, pt.x);
        break;
    case HitKind::ValueBox:
        if (const SettingItem* item = SelectedItem(st, hit.index)) {
            if (item->type == SettingType::Int && item->choiceNames && item->choiceCount > 0) {
                EndEdit(st, true);
                const int next = (static_cast<int>(GetValue(*item)) + 1) % item->choiceCount;
                SetValue(*item, next);
                RestartPreview(st);
                Redraw(st);
                break;
            }
        }
        st.activeSlider = hit.index;
        BeginEdit(st, hit);
        break;
    default:
        break;
    }
}

void OnMouseUp(ConfigState& st, POINT pt) {
    if (st.dragItem >= 0) {
        st.dragItem = -1;
        ReleaseCapture();
        RestartPreview(st);
        Redraw(st);
        return;
    }
    Hit hit = HitTest(st, pt);
    if (hit.kind != HitKind::None && hit == st.pressed) Activate(st, hit);
    st.pressed = {};
}

void OnMouseMove(ConfigState& st, POINT pt) {
    if (st.dragItem >= 0) {
        SetSliderFromX(st, st.dragItem, pt.x);
        return;
    }
    if (!st.trackingLeave) {
        TRACKMOUSEEVENT tme = { sizeof(tme), TME_LEAVE, st.hwnd, 0 };
        TrackMouseEvent(&tme);
        st.trackingLeave = true;
    }
    Hit hit = HitTest(st, pt);
    if (!(hit == st.hover)) {
        st.hover = hit;
        Redraw(st);
    }
}

void OnWheel(ConfigState& st, POINT screenPt, int delta) {
    POINT pt = screenPt;
    ScreenToClient(st.hwnd, &pt);
    EndEdit(st, true);
    int notches = delta / WHEEL_DELTA;
    if (notches == 0) notches = delta > 0 ? 1 : -1;
    if (pt.x < st.S(kSidebarW)) st.listScroll -= notches * st.S(kRowH) * 3;
    else st.detailScroll -= notches * st.S(80);
    ClampScroll(st);
    Redraw(st);
}

void AdjustActiveSlider(ConfigState& st, int direction, bool coarse) {
    const SettingItem* item = SelectedItem(st, st.activeSlider);
    if (!item || item->type == SettingType::Bool) return;
    double step = StepOf(*item) * (coarse ? 10.0 : 1.0);
    SetValue(*item, GetValue(*item) + direction * step);
    Redraw(st);
}

LRESULT CALLBACK ConfigWindowProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    ConfigState* st = GetState(hwnd);
    switch (msg) {
    case WM_NCCREATE: {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        auto* state = static_cast<ConfigState*>(cs->lpCreateParams);
        state->hwnd = hwnd;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(state));
        break;
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(hwnd, &ps);
        if (st) Paint(*st, dc);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_SIZE:
        if (st) {
            if (wParam != SIZE_MINIMIZED) EndEdit(*st, true);
            Redraw(*st);
        }
        return 0;
    case WM_GETMINMAXINFO:
        if (st) {
            auto* mmi = reinterpret_cast<MINMAXINFO*>(lParam);
            RECT rc = { 0, 0, st->S(760), st->S(540) };
            AdjustWindowRectExForDpi(&rc, WS_OVERLAPPEDWINDOW, FALSE, 0, GetDpiForWindow(hwnd));
            mmi->ptMinTrackSize = { rc.right - rc.left, rc.bottom - rc.top };
        }
        return 0;
    case WM_DPICHANGED:
        if (st) {
            EndEdit(*st, true);
            st->scale = HIWORD(wParam) / 96.0f;
            CreateFonts(*st);
            BuildRows(*st);
            RestartPreview(*st);
            const RECT* suggested = reinterpret_cast<const RECT*>(lParam);
            SetWindowPos(hwnd, nullptr, suggested->left, suggested->top, suggested->right - suggested->left,
                suggested->bottom - suggested->top, SWP_NOZORDER | SWP_NOACTIVATE);
            Redraw(*st);
        }
        return 0;
    case WM_SETTINGCHANGE:
        if (st && lParam && wcscmp(reinterpret_cast<const wchar_t*>(lParam), L"ImmersiveColorSet") == 0) {
            ApplyTheme(*st);
            Redraw(*st);
        }
        break;
    case WM_TIMER:
        if (st && wParam == kPreviewTimer && !IsIconic(hwnd)) {
            RenderPreviewFrame(*st);
            PresentPreview(*st);
        }
        return 0;
    case WM_LBUTTONDOWN:
        if (st) OnMouseDown(*st, { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) });
        return 0;
    case WM_LBUTTONUP:
        if (st) OnMouseUp(*st, { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) });
        return 0;
    case WM_MOUSEMOVE:
        if (st) OnMouseMove(*st, { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) });
        return 0;
    case WM_MOUSELEAVE:
        if (st) {
            st->trackingLeave = false;
            if (st->hover.kind != HitKind::None) {
                st->hover = {};
                Redraw(*st);
            }
        }
        return 0;
    case WM_MOUSEWHEEL:
        if (st) OnWheel(*st, { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) }, GET_WHEEL_DELTA_WPARAM(wParam));
        return 0;
    case WM_CAPTURECHANGED:
        if (st && st->dragItem >= 0 && reinterpret_cast<HWND>(lParam) != hwnd) {
            st->dragItem = -1;
            RestartPreview(*st);
            Redraw(*st);
        }
        return 0;
    case WM_KEYDOWN:
        if (!st) break;
        switch (wParam) {
        case VK_UP: MoveSelection(*st, -1); return 0;
        case VK_DOWN: MoveSelection(*st, 1); return 0;
        case VK_SPACE:
            g_RandomPool ^= (1ULL << st->selected);
            Redraw(*st);
            return 0;
        case VK_LEFT:
        case VK_RIGHT:
            AdjustActiveSlider(*st, wParam == VK_RIGHT ? 1 : -1, GetKeyState(VK_SHIFT) < 0);
            return 0;
        case VK_RETURN: FinishAndClose(*st, true); return 0;
        case VK_ESCAPE: FinishAndClose(*st, false); return 0;
        default: break;
        }
        break;
    case WM_KEYUP:
        if (st && (wParam == VK_LEFT || wParam == VK_RIGHT) && st->activeSlider >= 0) RestartPreview(*st);
        break;
    case kMsgEditDone:
        if (st) EndEdit(*st, wParam != 0);
        return 0;
    case WM_CTLCOLOREDIT:
        if (st) {
            HDC edc = reinterpret_cast<HDC>(wParam);
            SetTextColor(edc, st->theme.text);
            SetBkColor(edc, st->theme.bg);
            return reinterpret_cast<LRESULT>(st->editBrush);
        }
        break;
    case WM_CLOSE:
        if (st) {
            EndEdit(*st, true);
            if (!Snapshot::Capture().Matches(st->saved)) {
                int answer = MessageBoxW(hwnd, L"Save your changes before closing?", L"DualSaver",
                    MB_YESNOCANCEL | MB_ICONQUESTION);
                if (answer == IDCANCEL) return 0;
                FinishAndClose(*st, answer == IDYES);
                return 0;
            }
        }
        DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    default:
        break;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void ReleaseResources(ConfigState& st) {
    st.preview.reset();
    st.pv.Release();
    st.back.Release();
    st.fonts.Destroy();
    if (st.editBrush) DeleteObject(st.editBrush);
    st.editBrush = nullptr;
}

} // namespace
} // namespace config

using namespace config;

void ShowSettingsWindow(HINSTANCE hInstance)
{
    SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    Gdiplus::GdiplusStartupInput gdiplusInput;
    ULONG_PTR gdiplusToken = 0;
    Gdiplus::GdiplusStartup(&gdiplusToken, &gdiplusInput, nullptr);

    WNDCLASSEXW wc = { sizeof(wc) };
    wc.lpfnWndProc = ConfigWindowProc;
    wc.hInstance = hInstance;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hIcon = LoadIcon(hInstance, MAKEINTRESOURCE(IDI_DUALSCREENSAVER));
    wc.lpszClassName = L"DualSaverSettingsClass";
    RegisterClassExW(&wc);

    ConfigState st;
    st.saved = Snapshot::Capture();
    if (g_ModePrimary >= 0 && g_ModePrimary < ScreensaverRegistry::GetCount()) st.selected = g_ModePrimary;

    HWND hwnd = CreateWindowExW(0, wc.lpszClassName, L"DualSaver Settings", WS_OVERLAPPEDWINDOW,
        CW_USEDEFAULT, CW_USEDEFAULT, 100, 100, nullptr, nullptr, hInstance, &st);
    if (!hwnd) {
        Gdiplus::GdiplusShutdown(gdiplusToken);
        return;
    }

    st.scale = GetDpiForWindow(hwnd) / 96.0f;
    ApplyTheme(st);
    CreateFonts(st);
    BuildRows(st);
    RestartPreview(st);

    RECT rc = { 0, 0, st.S(kClientW), st.S(kClientH) };
    AdjustWindowRectExForDpi(&rc, WS_OVERLAPPEDWINDOW, FALSE, 0, GetDpiForWindow(hwnd));
    int winW = rc.right - rc.left;
    int winH = rc.bottom - rc.top;
    MONITORINFO mi = { sizeof(mi) };
    GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTOPRIMARY), &mi);
    int workW = mi.rcWork.right - mi.rcWork.left;
    int workH = mi.rcWork.bottom - mi.rcWork.top;
    if (winW > workW) winW = workW;
    if (winH > workH) winH = workH;
    SetWindowPos(hwnd, nullptr, mi.rcWork.left + (workW - winW) / 2, mi.rcWork.top + (workH - winH) / 2,
        winW, winH, SWP_NOZORDER);
    EnsureSelectedVisible(st);

    ShowWindow(hwnd, SW_SHOW);
    UpdateWindow(hwnd);
    SetTimer(hwnd, kPreviewTimer, 33, nullptr);

    MSG msg;
    while (GetMessage(&msg, nullptr, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }

    ReleaseResources(st);
    Gdiplus::GdiplusShutdown(gdiplusToken);
}
