#include "ConfigState.h"
#include "Settings.h"
#include <objidl.h>
#include <gdiplus.h>
#include <algorithm>
#include <cwchar>

namespace config {

namespace {

void PaintSidebar(ConfigState& st, HDC dc) {
    const Theme& t = st.theme;
    const int sw = st.S(kSidebarW);
    const int footerTop = ClientHeight(st.hwnd) - st.S(kFooterH);
    RECT side = { 0, 0, sw, footerTop };
    FillRectSolid(dc, side, t.sidebar);

    const int count = ScreensaverRegistry::GetCount();
    const uint64_t allMask = count >= 64 ? ~0ULL : ((1ULL << count) - 1);
    int inPool = 0;
    for (int i = 0; i < count; ++i) if (g_RandomPool & (1ULL << i)) inPool++;

    RECT title = { st.S(20), st.S(18), sw - st.S(110), st.S(40) };
    DrawTextIn(st, dc, L"Screensavers", title, st.fonts.section, t.text, DT_SINGLELINE | DT_VCENTER);

    wchar_t sub[96];
    if ((g_RandomPool & allMask) == 0) swprintf_s(sub, L"Random pool empty: all %d are used", count);
    else swprintf_s(sub, L"%d of %d in the random pool", inPool, count);
    RECT subRc = { st.S(20), st.S(42), sw - st.S(16), st.S(60) };
    DrawTextIn(st, dc, sub, subRc, st.fonts.note, t.muted, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);

    RECT full = { 0, 0, sw, footerTop };
    int noneW = MeasureWidth(dc, L"None", st.fonts.bodySemi) + st.S(16);
    int allW = MeasureWidth(dc, L"All", st.fonts.bodySemi) + st.S(16);
    RECT none = { sw - st.S(12) - noneW, st.S(16), sw - st.S(12), st.S(42) };
    RECT all = { none.left - allW, none.top, none.left, none.bottom };
    if (IsHover(st, HitKind::PoolAll)) FillRound(st, all, 4.0f * st.scale, t.hover);
    if (IsHover(st, HitKind::PoolNone)) FillRound(st, none, 4.0f * st.scale, t.hover);
    DrawTextIn(st, dc, L"All", all, st.fonts.bodySemi, t.accent, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    DrawTextIn(st, dc, L"None", none, st.fonts.bodySemi, t.accent, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    AddHit(st, all, HitKind::PoolAll, -1, full);
    AddHit(st, none, HitKind::PoolNone, -1, full);

    // Scrollable list
    RECT viewport = { 0, st.S(kListTop), sw, footerTop };
    int saved = SaveDC(dc);
    IntersectClipRect(dc, viewport.left, viewport.top, viewport.right, viewport.bottom);
    st.g->SetClip(Gdiplus::Rect(viewport.left, viewport.top, viewport.right - viewport.left, viewport.bottom - viewport.top));

    for (const auto& row : st.rows) {
        int y = viewport.top + row.y - st.listScroll;
        if (y + row.h < viewport.top || y > viewport.bottom) continue;
        if (row.isHeader) {
            RECT rc = { st.S(20), y + st.S(10), sw - st.S(16), y + row.h };
            DrawTextIn(st, dc, kCategoryNames[row.category], rc, st.fonts.caps, t.subtle, DT_SINGLELINE | DT_VCENTER);
            continue;
        }
        const auto* def = ScreensaverRegistry::GetById(row.id);
        bool isSelected = row.id == st.selected;
        RECT item = { st.S(8), y + st.S(2), sw - st.S(10), y + row.h - st.S(2) };
        if (isSelected) {
            FillRound(st, item, 5.0f * st.scale, t.selected);
            int barH = st.S(16);
            int barTop = (item.top + item.bottom - barH) / 2;
            RECT bar = { item.left, barTop, item.left + st.S(3), barTop + barH };
            FillRound(st, bar, 1.5f * st.scale, t.accent);
        }
        else if (IsHover(st, HitKind::ListRow, row.id) || IsHover(st, HitKind::ListCheck, row.id)) {
            FillRound(st, item, 5.0f * st.scale, t.hover);
        }

        int box = st.S(18);
        int boxTop = (item.top + item.bottom - box) / 2;
        RECT check = { st.S(20), boxTop, st.S(20) + box, boxTop + box };
        bool inPoolItem = (g_RandomPool & (1ULL << row.id)) != 0;
        DrawCheckbox(st, check, inPoolItem, IsHover(st, HitKind::ListCheck, row.id));

        int right = item.right - st.S(8);
        if (!g_RandomMode) {
            auto badge = [&](const wchar_t* text) {
                int bw = st.S(20);
                RECT b = { right - bw, (item.top + item.bottom) / 2 - st.S(10), right, (item.top + item.bottom) / 2 + st.S(10) };
                FillRound(st, b, 4.0f * st.scale, t.accent);
                DrawTextIn(st, dc, text, b, st.fonts.caps, t.onAccent, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
                right = b.left - st.S(4);
            };
            if (g_ModeSecondary == row.id) badge(L"2");
            if (g_ModePrimary == row.id) badge(L"1");
        }

        RECT name = { check.right + st.S(12), item.top, right - st.S(4), item.bottom };
        DrawTextIn(st, dc, def ? def->name : L"", name, isSelected ? st.fonts.bodySemi : st.fonts.body, t.text,
            DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);

        RECT checkHit = { st.S(12), item.top, check.right + st.S(6), item.bottom };
        AddHit(st, checkHit, HitKind::ListCheck, row.id, viewport);
        AddHit(st, item, HitKind::ListRow, row.id, viewport);
    }

    int viewH = viewport.bottom - viewport.top;
    if (st.listContentH > viewH) {
        int thumbH = (std::max)(st.S(32), viewH * viewH / st.listContentH);
        int thumbY = viewport.top + (viewH - thumbH) * st.listScroll / (st.listContentH - viewH);
        RECT thumb = { sw - st.S(6), thumbY + st.S(2), sw - st.S(3), thumbY + thumbH - st.S(2) };
        FillRound(st, thumb, 1.5f * st.scale, t.subtle, 160);
    }

    st.g->ResetClip();
    RestoreDC(dc, saved);

    RECT divider = { sw - 1, 0, sw, footerTop };
    FillRectSolid(dc, divider, t.border);
}

void PaintDetail(ConfigState& st, HDC dc) {
    const Theme& t = st.theme;
    const int sw = st.S(kSidebarW);
    const int cw = ClientWidth(st.hwnd);
    const int footerTop = DetailViewportH(st);
    RECT viewport = { sw, 0, cw, footerTop };
    FillRectSolid(dc, viewport, t.bg);

    const auto* def = ScreensaverRegistry::GetById(st.selected);
    if (!def) return;
    const SaverInfo* info = FindSaverInfo(*def);

    int saved = SaveDC(dc);
    IntersectClipRect(dc, viewport.left, viewport.top, viewport.right, viewport.bottom);
    st.g->SetClip(Gdiplus::Rect(viewport.left, viewport.top, viewport.right - viewport.left, viewport.bottom - viewport.top));

    const int x0 = sw + st.S(kPad);
    const int contentW = cw - x0 - st.S(kPad);
    int y = st.S(28) - st.detailScroll;

    // Header
    RECT cat = { x0, y, x0 + contentW, y + st.S(16) };
    DrawTextIn(st, dc, kCategoryNames[info ? info->category : CatRetro], cat, st.fonts.caps, t.accent, DT_SINGLELINE | DT_VCENTER);
    y += st.S(20);
    RECT title = { x0, y, x0 + contentW, y + st.S(38) };
    DrawTextIn(st, dc, def->name, title, st.fonts.title, t.text, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
    y += st.S(42);
    if (info) {
        int h = MeasureWrapped(dc, info->description, contentW, st.fonts.body);
        RECT desc = { x0, y, x0 + contentW, y + h };
        DrawTextIn(st, dc, info->description, desc, st.fonts.body, t.muted, DT_WORDBREAK);
        y += h;
    }
    y += st.S(22);

    // Preview and the options column beside it (stacked when the window is narrow)
    int pvW = (std::min)(st.S(400), contentW * 62 / 100);
    int colW = contentW - pvW - st.S(24);
    bool stacked = colW < st.S(200);
    if (stacked) {
        pvW = (std::min)(contentW, st.S(400));
        colW = contentW;
    }
    int pvH = pvW * 9 / 16;
    RECT frame = { x0, y, x0 + pvW, y + pvH };
    FillRound(st, frame, 8.0f * st.scale, RGB(0, 0, 0));
    StrokeRound(st, frame, 8.0f * st.scale, t.border);
    int inset = st.S(6);
    st.pvRect = { frame.left + inset, frame.top + inset, frame.right - inset, frame.bottom - inset };
    if (st.pvDC && st.pvW == st.pvRect.right - st.pvRect.left && st.pvH == st.pvRect.bottom - st.pvRect.top) {
        st.g->Flush(Gdiplus::FlushIntentionSync);
        BitBlt(dc, st.pvRect.left, st.pvRect.top, st.pvW, st.pvH, st.pvDC, 0, 0, SRCCOPY);
    }

    int cx = stacked ? x0 : frame.right + st.S(24);
    int cy = stacked ? frame.bottom + st.S(20) : frame.top;

    // Random pool card
    bool inPool = (g_RandomPool & (1ULL << st.selected)) != 0;
    RECT poolCard = { cx, cy, cx + colW, cy + st.S(64) };
    FillRound(st, poolCard, 8.0f * st.scale, t.card);
    StrokeRound(st, poolCard, 8.0f * st.scale, t.border);
    RECT poolLabel = { cx + st.S(16), cy + st.S(12), poolCard.right - st.S(64), cy + st.S(32) };
    DrawTextIn(st, dc, L"Random pool", poolLabel, st.fonts.bodySemi, t.text, DT_SINGLELINE | DT_VCENTER);
    RECT poolHint = { cx + st.S(16), cy + st.S(32), poolCard.right - st.S(64), cy + st.S(52) };
    DrawTextIn(st, dc, inPool ? L"Can be picked at random" : L"Never picked at random", poolHint, st.fonts.note, t.muted,
        DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
    RECT poolSwitch = { poolCard.right - st.S(56), cy + st.S(22), poolCard.right - st.S(16), cy + st.S(42) };
    DrawSwitch(st, poolSwitch, inPool, IsHover(st, HitKind::PoolSwitch), true);
    AddHit(st, poolCard, HitKind::PoolSwitch, -1, viewport);
    cy = poolCard.bottom + st.S(20);

    // Display assignment
    RECT showOn = { cx, cy, cx + colW, cy + st.S(16) };
    DrawTextIn(st, dc, L"SHOW ON", showOn, st.fonts.caps, t.subtle, DT_SINGLELINE | DT_VCENTER);
    cy += st.S(22);
    bool assignEnabled = !g_RandomMode;
    auto assignButton = [&](HitKind kind, const wchar_t* label, bool assigned) {
        RECT b = { cx, cy, cx + colW, cy + st.S(36) };
        std::wstring text = assigned ? std::wstring(L"\u2713  ") + label : std::wstring(label);
        DrawButton(st, dc, b, text, assigned && assignEnabled, IsHover(st, kind), assignEnabled);
        if (assignEnabled) AddHit(st, b, kind, -1, viewport);
        cy = b.bottom + st.S(8);
    };
    assignButton(HitKind::AssignPrimary, L"Primary display", g_ModePrimary == st.selected);
    assignButton(HitKind::AssignSecondary, L"Secondary display", g_ModeSecondary == st.selected);
    if (!assignEnabled) {
        std::wstring note = L"Randomize is on, so each display picks from the random pool.";
        int h = MeasureWrapped(dc, note, colW, st.fonts.note);
        RECT n = { cx, cy, cx + colW, cy + h };
        DrawTextIn(st, dc, note, n, st.fonts.note, t.muted, DT_WORDBREAK);
        cy += h;
    }

    y = (std::max)(static_cast<int>(frame.bottom), cy) + st.S(32);

    // Settings
    RECT section = { x0, y, x0 + contentW, y + st.S(28) };
    DrawTextIn(st, dc, L"Settings", section, st.fonts.section, t.text, DT_SINGLELINE | DT_VCENTER);
    if (!def->settings.empty()) {
        int resetW = MeasureWidth(dc, L"Reset to defaults", st.fonts.bodySemi) + st.S(16);
        RECT reset = { x0 + contentW - resetW, y, x0 + contentW, y + st.S(28) };
        if (IsHover(st, HitKind::ResetDefaults)) FillRound(st, reset, 4.0f * st.scale, t.hover);
        DrawTextIn(st, dc, L"Reset to defaults", reset, st.fonts.bodySemi, t.accent, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        AddHit(st, reset, HitKind::ResetDefaults, -1, viewport);
    }
    y += st.S(40);

    const int rowPadX = st.S(18);
    const int innerW = contentW - rowPadX * 2;
    std::vector<int> rowHeights;
    int cardH = 0;
    for (const auto& item : def->settings) {
        int h = st.S(44);
        if (item.description && item.description[0]) h += MeasureWrapped(dc, item.description, innerW, st.fonts.note) + st.S(2);
        rowHeights.push_back(h);
        cardH += h;
    }
    if (def->settings.empty()) cardH = st.S(56);

    RECT card = { x0, y, x0 + contentW, y + cardH + st.S(8) };
    FillRound(st, card, 8.0f * st.scale, t.card);
    StrokeRound(st, card, 8.0f * st.scale, t.border);

    if (def->settings.empty()) {
        RECT msg = { x0 + rowPadX, y, card.right - rowPadX, card.bottom };
        DrawTextIn(st, dc, L"This screensaver has no adjustable settings.", msg, st.fonts.body, t.muted, DT_SINGLELINE | DT_VCENTER);
    }

    int ry = y + st.S(4);
    for (size_t i = 0; i < def->settings.size(); ++i) {
        const auto& item = def->settings[i];
        int idx = static_cast<int>(i);
        int rowTop = ry;
        if (i > 0) {
            RECT line = { x0 + rowPadX, rowTop, card.right - rowPadX, rowTop + 1 };
            FillRectSolid(dc, line, t.border);
        }
        int lineMid = rowTop + st.S(22);
        int labelW = (std::min)(st.S(220), innerW * 38 / 100);
        RECT label = { x0 + rowPadX, rowTop, x0 + rowPadX + labelW, rowTop + st.S(44) };
        DrawTextIn(st, dc, DisplayLabel(item), label, st.fonts.body, t.text, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);

        if (item.type == SettingType::Bool) {
            bool on = *static_cast<bool*>(item.valPtr);
            RECT sw2 = { card.right - rowPadX - st.S(40), lineMid - st.S(10), card.right - rowPadX, lineMid + st.S(10) };
            std::wstring state = on ? L"On" : L"Off";
            RECT stateRc = { sw2.left - st.S(60), rowTop, sw2.left - st.S(12), rowTop + st.S(44) };
            DrawTextIn(st, dc, state, stateRc, st.fonts.body, t.muted, DT_SINGLELINE | DT_VCENTER | DT_RIGHT);
            DrawSwitch(st, sw2, on, IsHover(st, HitKind::BoolSwitch, idx), true);
            RECT hit = { label.left, rowTop, card.right - rowPadX, rowTop + st.S(44) };
            AddHit(st, hit, HitKind::BoolSwitch, idx, viewport);
        }
        else {
            RECT box = { card.right - rowPadX - st.S(76), lineMid - st.S(15), card.right - rowPadX, lineMid + st.S(15) };
            bool editing = st.editItem == idx && st.edit;
            bool boxHover = IsHover(st, HitKind::ValueBox, idx);
            FillRound(st, box, 4.0f * st.scale, boxHover ? t.hover : t.bg);
            StrokeRound(st, box, 4.0f * st.scale, editing ? t.accent : (boxHover ? t.subtle : t.border));
            if (!editing) DrawTextIn(st, dc, FormatDisplayValue(item), box, st.fonts.body, t.text, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            AddHit(st, box, HitKind::ValueBox, idx, viewport);

            RECT track = { label.right + st.S(16), lineMid - st.S(12), box.left - st.S(22), lineMid + st.S(12) };
            if (track.right - track.left > st.S(40)) {
                double range = item.maxVal - item.minVal;
                double fraction = range > 0 ? (GetValue(item) - item.minVal) / range : 0.0;
                bool sliderHover = IsHover(st, HitKind::Slider, idx) || st.activeSlider == idx;
                DrawSlider(st, track, fraction, sliderHover, st.dragItem == idx);
                RECT hit = { track.left - st.S(10), track.top, track.right + st.S(10), track.bottom };
                AddHit(st, hit, HitKind::Slider, idx, viewport);
            }
        }

        if (item.description && item.description[0]) {
            int h = rowHeights[i] - st.S(44) - st.S(2);
            RECT desc = { x0 + rowPadX, rowTop + st.S(40), card.right - rowPadX, rowTop + st.S(40) + h };
            DrawTextIn(st, dc, item.description, desc, st.fonts.note, t.subtle, DT_WORDBREAK);
        }
        ry += rowHeights[i];
    }

    y = card.bottom + st.S(kPad);
    st.detailContentH = y + st.detailScroll;

    int viewH = footerTop;
    if (st.detailContentH > viewH) {
        int thumbH = (std::max)(st.S(32), viewH * viewH / st.detailContentH);
        int thumbY = (viewH - thumbH) * st.detailScroll / (st.detailContentH - viewH);
        RECT thumb = { cw - st.S(6), thumbY + st.S(2), cw - st.S(3), thumbY + thumbH - st.S(2) };
        FillRound(st, thumb, 1.5f * st.scale, t.subtle, 160);
    }

    st.g->ResetClip();
    RestoreDC(dc, saved);
}

void PaintFooter(ConfigState& st, HDC dc) {
    const Theme& t = st.theme;
    const int cw = ClientWidth(st.hwnd);
    const int ch = ClientHeight(st.hwnd);
    RECT footer = { 0, ch - st.S(kFooterH), cw, ch };
    FillRectSolid(dc, footer, t.sidebar);
    RECT line = { 0, footer.top, cw, footer.top + 1 };
    FillRectSolid(dc, line, t.border);

    int mid = (footer.top + footer.bottom) / 2;
    RECT sw = { st.S(20), mid - st.S(10), st.S(60), mid + st.S(10) };
    DrawSwitch(st, sw, g_RandomMode != 0, IsHover(st, HitKind::Randomize), true);
    std::wstring label = L"Randomize on every launch";
    int labelW = MeasureWidth(dc, label, st.fonts.body);
    RECT labelRc = { sw.right + st.S(12), footer.top, sw.right + st.S(12) + labelW, footer.bottom };
    DrawTextIn(st, dc, label, labelRc, st.fonts.body, t.text, DT_SINGLELINE | DT_VCENTER);
    RECT randomHit = { sw.left - st.S(6), mid - st.S(16), labelRc.right + st.S(6), mid + st.S(16) };
    AddHit(st, randomHit, HitKind::Randomize, -1, footer);

    int bw = st.S(104), bh = st.S(34);
    RECT save = { cw - st.S(20) - bw, mid - bh / 2, cw - st.S(20), mid + bh / 2 };
    RECT cancel = { save.left - st.S(8) - bw, save.top, save.left - st.S(8), save.bottom };
    DrawButton(st, dc, cancel, L"Cancel", false, IsHover(st, HitKind::Cancel), true);
    DrawButton(st, dc, save, L"Save", true, IsHover(st, HitKind::Save), true);
    AddHit(st, cancel, HitKind::Cancel, -1, footer);
    AddHit(st, save, HitKind::Save, -1, footer);

    if (!Snapshot::Capture().Matches(st.saved)) {
        RECT note = { labelRc.right + st.S(16), footer.top, cancel.left - st.S(16), footer.bottom };
        DrawTextIn(st, dc, L"Unsaved changes", note, st.fonts.note, t.muted, DT_SINGLELINE | DT_VCENTER | DT_RIGHT | DT_END_ELLIPSIS);
    }
}

} // namespace

void Paint(ConfigState& st, HDC target) {
    int cw = ClientWidth(st.hwnd);
    int ch = ClientHeight(st.hwnd);
    if (cw <= 0 || ch <= 0) return;

    if (!st.backDC || st.backW != cw || st.backH != ch) {
        if (st.backDC) {
            SelectObject(st.backDC, st.backOld);
            DeleteDC(st.backDC);
            DeleteObject(st.backBmp);
        }
        st.backDC = CreateCompatibleDC(target);
        st.backBmp = CreateCompatibleBitmap(target, cw, ch);
        st.backOld = SelectObject(st.backDC, st.backBmp);
        st.backW = cw;
        st.backH = ch;
    }

    HDC dc = st.backDC;
    int saved = SaveDC(dc);
    SetBkMode(dc, TRANSPARENT);
    ClampScroll(st);
    st.hits.clear();

    Gdiplus::Graphics g(dc);
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
    st.g = &g;
    PaintSidebar(st, dc);
    PaintDetail(st, dc);
    PaintFooter(st, dc);
    g.Flush(Gdiplus::FlushIntentionSync);
    st.g = nullptr;

    RestoreDC(dc, saved);
    BitBlt(target, 0, 0, cw, ch, dc, 0, 0, SRCCOPY);
}

} // namespace config
