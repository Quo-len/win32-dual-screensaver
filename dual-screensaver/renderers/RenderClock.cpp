#include "framework.h"
#include "ScreensaverRegistry.h"
#include "ScreenData.h"
#include "../settings/ClockSettings.h"
#include "ColorTheme.h"
#include "GlyphAtlas.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace {

// Everything that moves or recolors the static parts of the clock; a change redraws it all.
struct ClockLayout {
    int width = 0;
    int height = 0;
    int digitCount = 0;
    int digitFontH = 0;
    uint32_t accentCol = 0;
    uint32_t hiCol = 0;
    bool showDate = false;
    bool showProgress = false;
    bool hasAmpm = false;
    bool pm = false;
    int day = 0;

    bool operator==(const ClockLayout&) const = default;
};

struct ClockState {
    ClockLayout layout;
    char drawnDigits[6] = { 0 };
    bool drumRolling[6] = { false };
    bool drawn = false;

    float digitOffset[6] = { 0 };
    char currentDigits[6] = { 0 };
    char targetDigits[6] = { 0 };
    int lastDigitCount = 0;

    GlyphAtlas digitAtlas;
    int digitFontH = 0;
    int digitCharW = 0;
    int digitCharH = 0;

    GlyphAtlas labelAtlas;
    int labelFontH = 0;
    int labelCharW = 0;
    int labelCharH = 0;

    PixelCanvas canvas;
};

static uint32_t BlendChannel(uint32_t a, uint32_t b, float t) {
    int ar = (a >> 16) & 0xFF, ag = (a >> 8) & 0xFF, ab = a & 0xFF;
    int br = (b >> 16) & 0xFF, bg = (b >> 8) & 0xFF, bb = b & 0xFF;
    int r = static_cast<int>(ar + (br - ar) * t + 0.5f);
    int g = static_cast<int>(ag + (bg - ag) * t + 0.5f);
    int bl = static_cast<int>(ab + (bb - ab) * t + 0.5f);
    return (static_cast<uint32_t>(std::clamp(r, 0, 255)) << 16) |
           (static_cast<uint32_t>(std::clamp(g, 0, 255)) << 8) |
            static_cast<uint32_t>(std::clamp(bl, 0, 255));
}

static void DrawBorderRect(PixelCanvas& canvas, int x, int y, int w, int h, uint32_t rgb) {
    if (w <= 0 || h <= 0) return;
    canvas.FillRect(x, y, w, 1, rgb);
    canvas.FillRect(x, y + h - 1, w, 1, rgb);
    canvas.FillRect(x, y, 1, h, rgb);
    canvas.FillRect(x + w - 1, y, 1, h, rgb);
}

static void DrawDrumBackground(PixelCanvas& canvas, int x, int y, int w, int h) {
    // Cylindrical vertical shading: darker at top/bottom, subtly lit in center
    for (int row = 0; row < h; ++row) {
        float ny = (static_cast<float>(row) / static_cast<float>((std::max)(1, h - 1))) * 2.0f - 1.0f;
        float shade = 1.0f - ny * ny;
        int r = 6 + static_cast<int>(shade * 14.0f);
        int g = 8 + static_cast<int>(shade * 19.0f);
        int b = 13 + static_cast<int>(shade * 26.0f);
        uint32_t rowCol = (static_cast<uint32_t>(r) << 16) | (static_cast<uint32_t>(g) << 8) | static_cast<uint32_t>(b);
        canvas.FillRect(x, y + row, w, 1, rowCol);
    }

    // Center mechanical split seam & inner top/bottom shadows
    canvas.FillRect(x + 1, y + 1, w - 2, 2, 0x040508);
    canvas.FillRect(x + 1, y + h - 3, w - 2, 2, 0x040508);
    canvas.FillRect(x + 2, y + h / 2, w - 4, 1, 0x070A10);
    DrawBorderRect(canvas, x, y, w, h, 0x27344A);
}

static void DrawAtlasText(PixelCanvas& canvas, const GlyphAtlas& atlas, int x, int y,
                          int charW, const char* str, uint32_t rgb) {
    for (int i = 0; str[i]; ++i) {
        if (str[i] != ' ') {
            atlas.DrawBlend(canvas, x + i * charW, y, str[i] - ' ', rgb);
        }
    }
}

static void BuildFontAtlas(HDC refDC, int fontH, bool bold, wchar_t firstChar, int count,
                           GlyphAtlas& atlas, int& outW, int& outH) {
    HFONT hFont = CreateFontA(
        fontH, 0, 0, 0, bold ? FW_BOLD : FW_SEMIBOLD, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, FIXED_PITCH | FF_MODERN, "Consolas");

    HGDIOBJ oldFont = SelectObject(refDC, hFont);
    TEXTMETRICA tm = {};
    GetTextMetricsA(refDC, &tm);
    outW = (std::max)(4, static_cast<int>(tm.tmAveCharWidth));
    outH = (std::max)(8, static_cast<int>(tm.tmHeight));
    SelectObject(refDC, oldFont);

    atlas.Build(refDC, hFont, firstChar, count);
    DeleteObject(hFont);
}

} // namespace

void RenderClock(HDC memDC, ScreenData* data, int width, int height, const RECT& rect) {
    if (width <= 0 || height <= 0) return;
    auto& state = data->GetCustomState<ClockState>(11);

    const bool showSeconds = g_ClockShowSeconds;
    const bool use24Hour = g_Clock24Hour;
    const int digitCount = showSeconds ? 6 : 4;
    const int colonCount = showSeconds ? 2 : 1;

    // Responsive sizing that fits cleanly from tiny /p preview windows up to 4K/ultrawide
    int targetDigitH = (std::min)(height / 3, width / (digitCount + 2));
    targetDigitH = (std::max)(18, targetDigitH);
    int targetLabelH = (std::max)(10, targetDigitH / 6);

    if (state.digitFontH != targetDigitH) {
        BuildFontAtlas(memDC, targetDigitH, true, L'0', 10, state.digitAtlas, state.digitCharW, state.digitCharH);
        state.digitFontH = targetDigitH;
    }
    if (state.labelFontH != targetLabelH) {
        BuildFontAtlas(memDC, targetLabelH, false, L' ', 95, state.labelAtlas, state.labelCharW, state.labelCharH);
        state.labelFontH = targetLabelH;
    }

    SYSTEMTIME st;
    GetLocalTime(&st);

    int hour = st.wHour;
    const char* ampm = nullptr;
    if (!use24Hour) {
        ampm = (hour >= 12) ? "PM" : "AM";
        hour = hour % 12;
        if (hour == 0) hour = 12;
    }

    char newDigits[6];
    newDigits[0] = static_cast<char>('0' + (hour / 10));
    newDigits[1] = static_cast<char>('0' + (hour % 10));
    newDigits[2] = static_cast<char>('0' + (st.wMinute / 10));
    newDigits[3] = static_cast<char>('0' + (st.wMinute % 10));
    newDigits[4] = static_cast<char>('0' + (st.wSecond / 10));
    newDigits[5] = static_cast<char>('0' + (st.wSecond % 10));

    if (state.currentDigits[0] == '\0' || state.lastDigitCount != digitCount) {
        for (int i = 0; i < 6; ++i) {
            state.currentDigits[i] = newDigits[i];
            state.targetDigits[i] = newDigits[i];
            state.digitOffset[i] = 0.0f;
        }
        state.lastDigitCount = digitCount;
    }

    const float rollStep = 0.12f * std::clamp(g_ClockRollSpeed, 0.4f, 2.5f);
    for (int i = 0; i < digitCount; ++i) {
        if (state.targetDigits[i] != newDigits[i]) {
            state.targetDigits[i] = newDigits[i];
        }
        if (state.currentDigits[i] != state.targetDigits[i]) {
            state.digitOffset[i] += rollStep;
            if (state.digitOffset[i] >= 1.0f) {
                state.currentDigits[i] = state.targetDigits[i];
                state.digitOffset[i] = 0.0f;
            }
        }
    }

    const uint32_t accentCol = GetColorThemeBase(g_ClockTheme, 0x00FF96);
    const uint32_t hiCol = GetColorThemeHighlight(g_ClockTheme, 0xC8FFE8);
    const uint32_t dimAccentCol = ScaleRgb(accentCol, 90);

    const int drumW = state.digitCharW + (std::max)(8, state.digitCharW / 3);
    const int drumH = state.digitCharH + (std::max)(10, state.digitCharH / 5);
    const int drumGap = (std::max)(3, drumW / 8);
    const int colonW = (std::max)(8, drumW / 3);
    const int ampmW = ampm ? (state.labelCharW * 2 + (std::max)(10, drumW / 4)) : 0;

    const int padX = (std::max)(10, drumW / 3);
    const int padY = (std::max)(8, drumH / 5);

    int rowW = digitCount * drumW + (digitCount - colonCount - 1) * drumGap + colonCount * (colonW + drumGap * 2);
    if (ampm) rowW += drumGap + ampmW;

    const int caseW = rowW + padX * 2;
    const int caseH = drumH + padY * 2;
    const int caseX = (width - caseW) / 2;
    const int caseY = (height - caseH) / 2;

    state.canvas.Begin(memDC, rect.left, rect.top, width, height);

    // The back buffer keeps the last frame, so only the moving parts are redrawn each frame:
    // the colons, the progress bar and any drum whose digit changed or is still rolling.
    ClockLayout layout;
    layout.width = width;
    layout.height = height;
    layout.digitCount = digitCount;
    layout.digitFontH = targetDigitH;
    layout.accentCol = accentCol;
    layout.hiCol = hiCol;
    layout.showDate = g_ClockShowDate;
    layout.showProgress = g_ClockShowProgress;
    layout.hasAmpm = ampm != nullptr;
    layout.pm = st.wHour >= 12;
    layout.day = st.wDay;

    const bool full = data->fullRedraw || !state.drawn || !(layout == state.layout) || !state.canvas.IsDirect();
    if (full) {
        state.canvas.Clear(0);
        state.layout = layout;
        state.drawn = true;
    } else {
        data->MarkClean();
    }
    auto markDirty = [&](int x, int y, int w, int h) {
        data->MarkDirty(RECT{ rect.left + x, rect.top + y, rect.left + x + w, rect.top + y + h });
    };

    // 1. Outer machined obsidian housing + corner accent ticks
    if (full) {
        state.canvas.FillRect(caseX, caseY, caseW, caseH, 0x090C12);
        DrawBorderRect(state.canvas, caseX, caseY, caseW, caseH, 0x1D2738);
        const int tickLen = (std::max)(5, (std::min)(14, caseH / 6));
        state.canvas.FillRect(caseX, caseY, tickLen, 1, accentCol);
        state.canvas.FillRect(caseX, caseY, 1, tickLen, accentCol);
        state.canvas.FillRect(caseX + caseW - tickLen, caseY, tickLen, 1, accentCol);
        state.canvas.FillRect(caseX + caseW - 1, caseY, 1, tickLen, accentCol);
        state.canvas.FillRect(caseX, caseY + caseH - 1, tickLen, 1, accentCol);
        state.canvas.FillRect(caseX, caseY + caseH - tickLen, 1, tickLen, accentCol);
        state.canvas.FillRect(caseX + caseW - tickLen, caseY + caseH - 1, tickLen, 1, accentCol);
        state.canvas.FillRect(caseX + caseW - 1, caseY + caseH - tickLen, 1, tickLen, accentCol);
    }

    // 2. Digit drums & breathing colons
    const float secPhase = (st.wMilliseconds / 1000.0f) * 3.14159265f * 2.0f;
    const float colonPulse = 0.55f + 0.45f * sinf(secPhase);
    const uint32_t colonCol = ScaleRgb(accentCol, static_cast<uint8_t>(colonPulse * 255.0f));
    const int pipSize = (std::max)(2, drumW / 9);

    int curX = caseX + padX;
    const int drumY = caseY + padY;

    for (int i = 0; i < digitCount; ++i) {
        const bool rolling = state.currentDigits[i] != state.targetDigits[i];
        if (full || rolling || state.drumRolling[i] || state.drawnDigits[i] != state.currentDigits[i]) {
            DrawDrumBackground(state.canvas, curX, drumY, drumW, drumH);

            const int textX = curX + (drumW - state.digitCharW) / 2;
            const int textY = drumY + (drumH - state.digitCharH) / 2;
            const int clipX0 = curX + 1;
            const int clipY0 = drumY + 1;
            const int clipX1 = curX + drumW - 1;
            const int clipY1 = drumY + drumH - 1;

            if (!rolling) {
                state.digitAtlas.DrawBlendClipped(state.canvas, textX, textY,
                    state.currentDigits[i] - '0', accentCol, clipX0, clipY0, clipX1, clipY1);
            } else {
                const float t = state.digitOffset[i];
                const float ease = t * t * (3.0f - 2.0f * t);
                const int yOffset = static_cast<int>(ease * drumH + 0.5f);
                const uint32_t rollCol = BlendChannel(accentCol, hiCol, sinf(t * 3.14159265f) * 0.45f);

                state.digitAtlas.DrawBlendClipped(state.canvas, textX, textY - yOffset,
                    state.currentDigits[i] - '0', rollCol, clipX0, clipY0, clipX1, clipY1);
                state.digitAtlas.DrawBlendClipped(state.canvas, textX, textY + drumH - yOffset,
                    state.targetDigits[i] - '0', rollCol, clipX0, clipY0, clipX1, clipY1);
            }
            markDirty(curX, drumY, drumW, drumH);
        }
        state.drumRolling[i] = rolling;
        state.drawnDigits[i] = state.currentDigits[i];

        curX += drumW;
        if (i == 1 || (showSeconds && i == 3)) {
            curX += drumGap;
            const int pipX = curX + (colonW - pipSize) / 2;
            const int pipY0 = drumY + drumH / 3 - pipSize / 2;
            const int pipY1 = drumY + (drumH * 2) / 3 - pipSize / 2;
            state.canvas.FillRect(pipX, pipY0, pipSize, pipSize, colonCol);
            state.canvas.FillRect(pipX, pipY1, pipSize, pipSize, colonCol);
            markDirty(pipX, pipY0, pipSize, pipSize);
            markDirty(pipX, pipY1, pipSize, pipSize);
            curX += colonW + drumGap;
        } else if (i + 1 < digitCount) {
            curX += drumGap;
        }
    }

    // 3. Optional AM/PM badge inside housing
    if (ampm && full) {
        curX += drumGap;
        const int badgeW = ampmW;
        const int badgeH = state.labelCharH + 8;
        const int badgeY = drumY + (drumH - badgeH) / 2;
        state.canvas.FillRect(curX, badgeY, badgeW, badgeH, 0x0E131D);
        DrawBorderRect(state.canvas, curX, badgeY, badgeW, badgeH, 0x27344A);
        DrawAtlasText(state.canvas, state.labelAtlas,
            curX + (badgeW - state.labelCharW * 2) / 2, badgeY + 4, state.labelCharW, ampm, hiCol);
    }

    // 4. Optional Date Header above housing
    if (full && g_ClockShowDate && caseY > state.labelCharH + 12) {
        static const char* const DAYS[7] = {
            "SUNDAY", "MONDAY", "TUESDAY", "WEDNESDAY", "THURSDAY", "FRIDAY", "SATURDAY"
        };
        static const char* const MONTHS[12] = {
            "JANUARY", "FEBRUARY", "MARCH", "APRIL", "MAY", "JUNE",
            "JULY", "AUGUST", "SEPTEMBER", "OCTOBER", "NOVEMBER", "DECEMBER"
        };
        char dateBuf[64];
        const int dow = std::clamp(static_cast<int>(st.wDayOfWeek), 0, 6);
        const int mon = std::clamp(static_cast<int>(st.wMonth) - 1, 0, 11);
        sprintf_s(dateBuf, "%s, %s %d, %04d", DAYS[dow], MONTHS[mon], st.wDay, st.wYear);

        const int dateW = static_cast<int>(std::strlen(dateBuf)) * state.labelCharW;
        const int dateX = (width - dateW) / 2;
        const int dateY = caseY - state.labelCharH - (std::max)(8, padY / 2);
        DrawAtlasText(state.canvas, state.labelAtlas, dateX, dateY, state.labelCharW, dateBuf, 0x9BB0C8);
    }

    // 5. Optional Seconds Progress Bar below housing
    if (g_ClockShowProgress && caseY + caseH + 16 < height) {
        const int barH = (std::max)(3, state.labelCharH / 4);
        const int barY = caseY + caseH + (std::max)(8, padY / 2);
        state.canvas.FillRect(caseX, barY, caseW, barH, 0x101622);
        const float secFrac = (static_cast<float>(st.wSecond) + st.wMilliseconds / 1000.0f) / 60.0f;
        const int fillW = std::clamp(static_cast<int>(secFrac * caseW + 0.5f), 0, caseW);
        if (fillW > 0) {
            state.canvas.FillRect(caseX, barY, fillW, barH, dimAccentCol);
            const int tipW = (std::min)(fillW, (std::max)(4, barH * 2));
            state.canvas.FillRect(caseX + fillW - tipW, barY, tipW, barH, accentCol);
        }
        markDirty(caseX, barY, caseW, barH);
    }

    state.canvas.End(memDC);
}

REGISTER_SCREENSAVER(
    11,
    L"Odometer Clock",
    "clock",
    { "clock", "odometer" },
    WRAP_LEGACY(RenderClock),
    GetClockSettings(),
    true
);
