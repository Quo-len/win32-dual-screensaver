// Painting of the SDL settings window: saver list, detail pane and footer.
#include "ConfigScreenState.h"
#include "ScreensaverRegistry.h"
#include "Settings.h"
#include <algorithm>
#include <cwchar>

namespace config::sdl {

namespace {

void PaintSidebar(State& st) {
    const Theme& t = st.theme;
    ui::Painter& p = st.painter;
    const Fonts& f = st.fonts;
    const int sw = st.S(kSidebarW);
    const int footerTop = st.height - st.S(kFooterH);
    p.FillRect({ 0, 0, sw, footerTop }, t.sidebar);

    const int count = ScreensaverRegistry::GetCount();
    int inPool = 0;
    for (int i = 0; i < count; ++i) {
        if (InRandomPool(i)) inPool++;
    }

    f.section.Draw(p, L"Screensavers", { st.S(20), st.S(18), sw - st.S(110), st.S(40) }, t.text, ui::kVCenter);
    wchar_t sub[96];
    if ((g_RandomPool & AllSaversMask()) == 0) std::swprintf(sub, 96, L"Random pool empty: all %d are used", count);
    else std::swprintf(sub, 96, L"%d of %d in the random pool", inPool, count);
    f.note.Draw(p, sub, { st.S(20), st.S(42), sw - st.S(16), st.S(60) }, t.muted, ui::kVCenter | ui::kEllipsis);

    const Rect full = { 0, 0, sw, footerTop };
    const int noneW = f.bodySemi.Width(L"None") + st.S(16);
    const int allW = f.bodySemi.Width(L"All") + st.S(16);
    const Rect none = { sw - st.S(12) - noneW, st.S(16), sw - st.S(12), st.S(42) };
    const Rect all = { none.x0 - allW, none.y0, none.x0, none.y1 };
    if (IsHover(st, HitKind::PoolAll)) p.FillRound(all, 4.0f * st.scale, t.hover);
    if (IsHover(st, HitKind::PoolNone)) p.FillRound(none, 4.0f * st.scale, t.hover);
    f.bodySemi.Draw(p, L"All", all, t.accent, ui::kCenter | ui::kVCenter);
    f.bodySemi.Draw(p, L"None", none, t.accent, ui::kCenter | ui::kVCenter);
    AddHit(st, all, HitKind::PoolAll, -1, full);
    AddHit(st, none, HitKind::PoolNone, -1, full);

    // Scrollable list
    const Rect viewport = { 0, st.S(kListTop), sw, footerTop };
    p.PushClip(viewport);
    for (const ListRow& row : st.rows) {
        const int y = viewport.y0 + row.y - st.listScroll;
        if (y + row.h < viewport.y0 || y > viewport.y1) continue;
        if (row.isHeader) {
            f.caps.Draw(p, kCategoryNames[row.category], { st.S(20), y + st.S(10), sw - st.S(16), y + row.h },
                        t.subtle, ui::kVCenter);
            continue;
        }
        const ScreensaverDef* def = ScreensaverRegistry::GetById(row.id);
        const bool isSelected = row.id == st.selected;
        const Rect item = { st.S(8), y + st.S(2), sw - st.S(10), y + row.h - st.S(2) };
        if (isSelected) {
            p.FillRound(item, 5.0f * st.scale, t.selected);
            const int barH = st.S(16);
            const int barTop = (item.y0 + item.y1 - barH) / 2;
            p.FillRound({ item.x0, barTop, item.x0 + st.S(3), barTop + barH }, 1.5f * st.scale, t.accent);
        } else if (IsHover(st, HitKind::ListRow, row.id) || IsHover(st, HitKind::ListCheck, row.id)) {
            p.FillRound(item, 5.0f * st.scale, t.hover);
        }

        const int box = st.S(18);
        const int boxTop = (item.y0 + item.y1 - box) / 2;
        const Rect check = { st.S(20), boxTop, st.S(20) + box, boxTop + box };
        DrawCheckbox(st, check, InRandomPool(row.id), IsHover(st, HitKind::ListCheck, row.id));

        int right = item.x1 - st.S(8);
        if (!g_RandomMode) {
            const auto badge = [&](const wchar_t* text) {
                const int mid = (item.y0 + item.y1) / 2;
                const Rect b = { right - st.S(20), mid - st.S(10), right, mid + st.S(10) };
                p.FillRound(b, 4.0f * st.scale, t.accent);
                f.caps.Draw(p, text, b, t.onAccent, ui::kCenter | ui::kVCenter);
                right = b.x0 - st.S(4);
            };
            if (g_ModeSecondary == row.id) badge(L"2");
            if (g_ModePrimary == row.id) badge(L"1");
        }

        const Rect name = { check.x1 + st.S(12), item.y0, right - st.S(4), item.y1 };
        (isSelected ? f.bodySemi : f.body).Draw(p, def ? def->name : L"", name, t.text, ui::kVCenter | ui::kEllipsis);

        AddHit(st, { st.S(12), item.y0, check.x1 + st.S(6), item.y1 }, HitKind::ListCheck, row.id, viewport);
        AddHit(st, item, HitKind::ListRow, row.id, viewport);
    }

    const int viewH = viewport.H();
    if (st.listContentH > viewH) {
        const int thumbH = std::max(st.S(32), viewH * viewH / st.listContentH);
        const int thumbY = viewport.y0 + (viewH - thumbH) * st.listScroll / (st.listContentH - viewH);
        p.FillRound({ sw - st.S(6), thumbY + st.S(2), sw - st.S(3), thumbY + thumbH - st.S(2) }, 1.5f * st.scale, t.subtle, 160);
    }
    p.PopClip();

    p.FillRect({ sw - 1, 0, sw, footerTop }, t.border);
}

void PaintValueEdit(State& st, const Rect& box) {
    const Theme& t = st.theme;
    const ui::TextFont& font = st.fonts.body;
    const std::wstring text(st.edit.text.begin(), st.edit.text.end());
    const int w = font.Width(text);
    const int x = box.x0 + (box.W() - w) / 2;
    const int y = (box.y0 + box.y1 - font.Height()) / 2;
    st.painter.PushClip({ box.x0 + st.S(4), box.y0, box.x1 - st.S(4), box.y1 });
    if (st.edit.selectAll && w > 0) {
        st.painter.FillRect({ x, y, x + w, y + font.Height() }, t.accent);
        font.Draw(st.painter, text, { x, y, x + w, y + font.Height() }, t.onAccent, ui::kLeft);
    } else {
        font.Draw(st.painter, text, { x, y, x + w, y + font.Height() }, t.text, ui::kLeft);
        st.painter.FillRect({ x + w, y, x + w + std::max(1, st.S(1)), y + font.Height() }, t.text);
    }
    st.painter.PopClip();
}

void PaintDetail(State& st) {
    const Theme& t = st.theme;
    ui::Painter& p = st.painter;
    const Fonts& f = st.fonts;
    const int sw = st.S(kSidebarW);
    const int cw = st.width;
    const int footerTop = DetailViewportH(st);
    const Rect viewport = { sw, 0, cw, footerTop };
    p.FillRect(viewport, t.bg);

    const ScreensaverDef* def = ScreensaverRegistry::GetById(st.selected);
    if (!def) return;
    const SaverInfo* info = FindSaverInfo(*def);

    p.PushClip(viewport);
    const int x0 = sw + st.S(kPad);
    const int contentW = cw - x0 - st.S(kPad);
    int y = st.S(28) - st.detailScroll;

    // Header
    f.caps.Draw(p, kCategoryNames[CategoryOf(*def)], { x0, y, x0 + contentW, y + st.S(16) }, t.accent, ui::kVCenter);
    y += st.S(20);
    f.title.Draw(p, def->name, { x0, y, x0 + contentW, y + st.S(38) }, t.text, ui::kVCenter | ui::kEllipsis);
    y += st.S(42);
    if (info) {
        const int h = f.body.WrappedHeight(info->description, contentW);
        f.body.Draw(p, info->description, { x0, y, x0 + contentW, y + h }, t.muted, ui::kWrap);
        y += h;
    }
    y += st.S(22);

    // Preview and the options column beside it (stacked when the window is narrow)
    int pvW = std::min(st.S(400), contentW * 62 / 100);
    int colW = contentW - pvW - st.S(24);
    const bool stacked = colW < st.S(200);
    if (stacked) {
        pvW = std::min(contentW, st.S(400));
        colW = contentW;
    }
    const int pvH = pvW * 9 / 16;
    const Rect frame = { x0, y, x0 + pvW, y + pvH };
    p.FillRound(frame, 8.0f * st.scale, 0);
    p.StrokeRound(frame, 8.0f * st.scale, t.border);
    const int inset = st.S(6);
    st.pvRect = { frame.x0 + inset, frame.y0 + inset, frame.x1 - inset, frame.y1 - inset };

    const int cx = stacked ? x0 : frame.x1 + st.S(24);
    int cy = stacked ? frame.y1 + st.S(20) : frame.y0;

    // Random pool card
    const bool inPool = InRandomPool(st.selected);
    const Rect poolCard = { cx, cy, cx + colW, cy + st.S(64) };
    p.FillRound(poolCard, 8.0f * st.scale, t.card);
    p.StrokeRound(poolCard, 8.0f * st.scale, t.border);
    f.bodySemi.Draw(p, L"Random pool", { cx + st.S(16), cy + st.S(12), poolCard.x1 - st.S(64), cy + st.S(32) }, t.text, ui::kVCenter);
    f.note.Draw(p, inPool ? L"Can be picked at random" : L"Never picked at random",
                { cx + st.S(16), cy + st.S(32), poolCard.x1 - st.S(64), cy + st.S(52) }, t.muted, ui::kVCenter | ui::kEllipsis);
    DrawSwitch(st, { poolCard.x1 - st.S(56), cy + st.S(22), poolCard.x1 - st.S(16), cy + st.S(42) }, inPool,
               IsHover(st, HitKind::PoolSwitch));
    AddHit(st, poolCard, HitKind::PoolSwitch, -1, viewport);
    cy = poolCard.y1 + st.S(20);

    // Display assignment
    f.caps.Draw(p, L"SHOW ON", { cx, cy, cx + colW, cy + st.S(16) }, t.subtle, ui::kVCenter);
    cy += st.S(22);
    const bool assignEnabled = !g_RandomMode;
    const auto assignButton = [&](HitKind kind, const wchar_t* label, bool assigned) {
        const Rect b = { cx, cy, cx + colW, cy + st.S(36) };
        DrawButton(st, b, label, assigned && assignEnabled, IsHover(st, kind), assignEnabled, assigned);
        if (assignEnabled) AddHit(st, b, kind, -1, viewport);
        cy = b.y1 + st.S(8);
    };
    assignButton(HitKind::AssignPrimary, L"Primary display", g_ModePrimary == st.selected);
    assignButton(HitKind::AssignSecondary, L"Secondary display", g_ModeSecondary == st.selected);
    if (!assignEnabled) {
        const wchar_t* note = L"Randomize is on, so each display picks from the random pool.";
        const int h = f.note.WrappedHeight(note, colW);
        f.note.Draw(p, note, { cx, cy, cx + colW, cy + h }, t.muted, ui::kWrap);
        cy += h;
    }

    y = std::max(frame.y1, cy) + st.S(32);

    // Settings
    f.section.Draw(p, L"Settings", { x0, y, x0 + contentW, y + st.S(28) }, t.text, ui::kVCenter);
    if (!def->settings.empty()) {
        const int resetW = f.bodySemi.Width(L"Reset to defaults") + st.S(16);
        const Rect reset = { x0 + contentW - resetW, y, x0 + contentW, y + st.S(28) };
        if (IsHover(st, HitKind::ResetDefaults)) p.FillRound(reset, 4.0f * st.scale, t.hover);
        f.bodySemi.Draw(p, L"Reset to defaults", reset, t.accent, ui::kCenter | ui::kVCenter);
        AddHit(st, reset, HitKind::ResetDefaults, -1, viewport);
    }
    y += st.S(40);

    const int rowPadX = st.S(18);
    const int innerW = contentW - rowPadX * 2;
    std::vector<int> rowHeights;
    int cardH = 0;
    for (const SettingItem& item : def->settings) {
        int h = st.S(44);
        if (item.description && item.description[0]) h += f.note.WrappedHeight(item.description, innerW) + st.S(2);
        rowHeights.push_back(h);
        cardH += h;
    }
    if (def->settings.empty()) cardH = st.S(56);

    const Rect card = { x0, y, x0 + contentW, y + cardH + st.S(8) };
    p.FillRound(card, 8.0f * st.scale, t.card);
    p.StrokeRound(card, 8.0f * st.scale, t.border);
    if (def->settings.empty()) {
        f.body.Draw(p, L"This screensaver has no adjustable settings.", { x0 + rowPadX, y, card.x1 - rowPadX, card.y1 },
                    t.muted, ui::kVCenter);
    }

    int ry = y + st.S(4);
    for (size_t i = 0; i < def->settings.size(); ++i) {
        const SettingItem& item = def->settings[i];
        const int idx = static_cast<int>(i);
        const int rowTop = ry;
        if (i > 0) p.FillRect({ x0 + rowPadX, rowTop, card.x1 - rowPadX, rowTop + 1 }, t.border);
        const int lineMid = rowTop + st.S(22);
        const int labelW = std::min(st.S(220), innerW * 38 / 100);
        const Rect label = { x0 + rowPadX, rowTop, x0 + rowPadX + labelW, rowTop + st.S(44) };
        f.body.Draw(p, DisplayLabel(item), label, t.text, ui::kVCenter | ui::kEllipsis);

        if (item.type == SettingType::Bool) {
            const bool on = *static_cast<bool*>(item.valPtr);
            const Rect sw2 = { card.x1 - rowPadX - st.S(40), lineMid - st.S(10), card.x1 - rowPadX, lineMid + st.S(10) };
            f.body.Draw(p, on ? L"On" : L"Off", { sw2.x0 - st.S(60), rowTop, sw2.x0 - st.S(12), rowTop + st.S(44) }, t.muted,
                        ui::kVCenter | ui::kRight);
            DrawSwitch(st, sw2, on, IsHover(st, HitKind::BoolSwitch, idx));
            AddHit(st, { label.x0, rowTop, card.x1 - rowPadX, rowTop + st.S(44) }, HitKind::BoolSwitch, idx, viewport);
        } else {
            const Rect box = { card.x1 - rowPadX - st.S(76), lineMid - st.S(15), card.x1 - rowPadX, lineMid + st.S(15) };
            const bool editing = st.edit.item == idx;
            const bool boxHover = IsHover(st, HitKind::ValueBox, idx);
            p.FillRound(box, 4.0f * st.scale, boxHover && !editing ? t.hover : t.bg);
            p.StrokeRound(box, 4.0f * st.scale, editing ? t.accent : (boxHover ? t.subtle : t.border));
            if (editing) PaintValueEdit(st, box);
            else f.body.Draw(p, FormatDisplayValue(item), box, t.text, ui::kCenter | ui::kVCenter);
            AddHit(st, box, HitKind::ValueBox, idx, viewport);

            const Rect track = { label.x1 + st.S(16), lineMid - st.S(12), box.x0 - st.S(22), lineMid + st.S(12) };
            if (track.W() > st.S(40)) {
                const double range = item.maxVal - item.minVal;
                const double fraction = range > 0 ? (GetValue(item) - item.minVal) / range : 0.0;
                const bool sliderHover = IsHover(st, HitKind::Slider, idx) || st.activeSlider == idx;
                DrawSlider(st, track, fraction, sliderHover, st.dragItem == idx);
                AddHit(st, { track.x0 - st.S(10), track.y0, track.x1 + st.S(10), track.y1 }, HitKind::Slider, idx, viewport);
            }
        }

        if (item.description && item.description[0]) {
            const int h = rowHeights[i] - st.S(44) - st.S(2);
            f.note.Draw(p, item.description, { x0 + rowPadX, rowTop + st.S(40), card.x1 - rowPadX, rowTop + st.S(40) + h },
                        t.subtle, ui::kWrap);
        }
        ry += rowHeights[i];
    }

    y = card.y1 + st.S(kPad);
    st.detailContentH = y + st.detailScroll;

    const int viewH = footerTop;
    if (st.detailContentH > viewH) {
        const int thumbH = std::max(st.S(32), viewH * viewH / st.detailContentH);
        const int thumbY = (viewH - thumbH) * st.detailScroll / (st.detailContentH - viewH);
        p.FillRound({ cw - st.S(6), thumbY + st.S(2), cw - st.S(3), thumbY + thumbH - st.S(2) }, 1.5f * st.scale, t.subtle, 160);
    }
    p.PopClip();
}

void PaintFooter(State& st) {
    const Theme& t = st.theme;
    ui::Painter& p = st.painter;
    const int cw = st.width;
    const Rect footer = { 0, st.height - st.S(kFooterH), cw, st.height };
    p.FillRect(footer, t.sidebar);
    p.FillRect({ 0, footer.y0, cw, footer.y0 + 1 }, t.border);

    const int mid = (footer.y0 + footer.y1) / 2;
    const Rect sw = { st.S(20), mid - st.S(10), st.S(60), mid + st.S(10) };
    DrawSwitch(st, sw, g_RandomMode != 0, IsHover(st, HitKind::Randomize));
    const wchar_t* label = L"Randomize on every launch";
    const Rect labelRc = { sw.x1 + st.S(12), footer.y0, sw.x1 + st.S(12) + st.fonts.body.Width(label), footer.y1 };
    st.fonts.body.Draw(p, label, labelRc, t.text, ui::kVCenter);
    AddHit(st, { sw.x0 - st.S(6), mid - st.S(16), labelRc.x1 + st.S(6), mid + st.S(16) }, HitKind::Randomize, -1, footer);

    const int bw = st.S(104), bh = st.S(34);
    const Rect save = { cw - st.S(20) - bw, mid - bh / 2, cw - st.S(20), mid + bh / 2 };
    const Rect cancel = { save.x0 - st.S(8) - bw, save.y0, save.x0 - st.S(8), save.y1 };
    DrawButton(st, cancel, L"Cancel", false, IsHover(st, HitKind::Cancel), true);
    DrawButton(st, save, L"Save", true, IsHover(st, HitKind::Save), true);
    AddHit(st, cancel, HitKind::Cancel, -1, footer);
    AddHit(st, save, HitKind::Save, -1, footer);

    if (!Snapshot::Capture().Matches(st.saved)) {
        st.fonts.note.Draw(p, L"Unsaved changes", { labelRc.x1 + st.S(16), footer.y0, cancel.x0 - st.S(16), footer.y1 },
                           t.muted, ui::kVCenter | ui::kRight | ui::kEllipsis);
    }
}

} // namespace

void Paint(State& st) {
    st.painter.Begin({ st.pixels.data(), st.width, st.height, st.width });
    ClampScroll(st);
    st.hits.clear();
    PaintSidebar(st);
    PaintDetail(st);
    PaintFooter(st);
}

} // namespace config::sdl
