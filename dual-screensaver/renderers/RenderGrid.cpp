#include "framework.h"
#include "ScreensaverRegistry.h"
#include "ScreenData.h"
#include "Settings.h"
#include "GlyphAtlas.h"
#include "Random.h"
#include "Clock.h"

namespace {

constexpr char GRID_CODES[12][3] = {
    "55", "BD", "1C", "E9", "7A", "FF", "1A", "C3", "00", "8F", "42", "4B"
};

struct GridState {
    std::vector<uint8_t> hexGrid;
    int hexCols = 0;
    int hexRows = 0;
    int activeRow = 0;
    int activeCol = 0;
    bool isRowActive = true;
    DWORD lastHexUpdate = 0;
    HFONT hHexFont = nullptr;
    int hexLastWidth = 0;
    int cWidth = 0;
    int cHeight = 0;
    GlyphAtlas atlas;
    PixelCanvas canvas;

    ~GridState() {
        if (hHexFont) DeleteObject(hHexFont);
    }
};

} // namespace

void RenderGrid(HDC memDC, ScreenData* data, int width, int height, const RECT& rect) {
    if (width <= 0 || height <= 0) return;

    auto& state = data->GetCustomState<GridState>(8);

    if (state.hexLastWidth != width || state.hHexFont == NULL) {
        if (state.hHexFont) DeleteObject(state.hHexFont);

        int fontHeight = (width / 45) * 2;
        if (fontHeight < 12) fontHeight = 12;

        state.hHexFont = CreateFontA(fontHeight, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
            OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
            FIXED_PITCH | FF_MODERN, "Consolas");

        HGDIOBJ oldFont = SelectObject(memDC, state.hHexFont);
        TEXTMETRIC tm;
        GetTextMetrics(memDC, &tm);
        state.cWidth = tm.tmAveCharWidth > 0 ? tm.tmAveCharWidth : 8;
        state.cHeight = tm.tmHeight > 0 ? tm.tmHeight : 16;
        SelectObject(memDC, oldFont);

        state.atlas.Build(memDC, state.hHexFont, L' ', 95);
        state.hexLastWidth = width;
    }

    const int cWidth = state.cWidth;
    const int cHeight = state.cHeight;

    const int cellSizeX = cWidth * 4;
    const int cellSizeY = (int)(cHeight * 1.5);

    int targetCols = width / cellSizeX;
    int targetRows = height / cellSizeY;

    if (targetCols <= 0) targetCols = 1;
    if (targetRows <= 0) targetRows = 1;

    if (state.hexCols != targetCols || state.hexRows != targetRows || state.hexGrid.empty()) {
        state.hexCols = targetCols;
        state.hexRows = targetRows;
        state.hexGrid.resize(static_cast<size_t>(targetCols) * targetRows);
        for (int i = 0; i < targetCols * targetRows; i++) {
            state.hexGrid[i] = static_cast<uint8_t>(Rand() % 11);
        }
        state.activeRow = Rand() % targetRows;
        state.activeCol = Rand() % targetCols;
        state.isRowActive = true;
        state.lastHexUpdate = (DWORD)NowMs();
    }

    DWORD now = (DWORD)NowMs();
    if (now - state.lastHexUpdate > 800) {
        if (state.isRowActive) {
            state.activeCol = Rand() % state.hexCols;
            state.isRowActive = false;
        }
        else {
            state.activeRow = Rand() % state.hexRows;
            state.isRowActive = true;
        }
        state.lastHexUpdate = now;
    }

    const int gridW = state.hexCols * cellSizeX;
    const int gridH = state.hexRows * cellSizeY;
    const int startX = (width - gridW) / 2;
    const int startY = (height - gridH) / 2;

    state.canvas.Begin(memDC, rect.left, rect.top, width, height);

    // Outer corner brackets (2px thick, 0x00B4FF)
    constexpr uint32_t COL_OUTER = 0x00B4FF;
    constexpr uint32_t COL_CROSS = 0x1E3C5A;
    constexpr uint32_t COL_HIGHLIGHT = 0xFF3C3C;
    const int br = 40;
    const int pad = 15;

    // Top-left
    state.canvas.FillRect(startX - pad, startY - pad, 2, br, COL_OUTER);
    state.canvas.FillRect(startX - pad, startY - pad, br, 2, COL_OUTER);
    // Top-right
    state.canvas.FillRect(startX + gridW + pad - br, startY - pad, br, 2, COL_OUTER);
    state.canvas.FillRect(startX + gridW + pad - 1, startY - pad, 2, br, COL_OUTER);
    // Bottom-left
    state.canvas.FillRect(startX - pad, startY + gridH + pad - br, 2, br, COL_OUTER);
    state.canvas.FillRect(startX - pad, startY + gridH + pad - 1, br, 2, COL_OUTER);
    // Bottom-right
    state.canvas.FillRect(startX + gridW + pad - br, startY + gridH + pad - 1, br, 2, COL_OUTER);
    state.canvas.FillRect(startX + gridW + pad - 1, startY + gridH + pad - br, 2, br, COL_OUTER);

    // Grid intersection crosses
    for (int r = 0; r <= state.hexRows; r++) {
        const int cy = startY + r * cellSizeY;
        for (int c = 0; c <= state.hexCols; c++) {
            const int cx = startX + c * cellSizeX;
            state.canvas.FillRect(cx - 6, cy, 13, 1, COL_CROSS);
            state.canvas.FillRect(cx, cy - 6, 1, 13, COL_CROSS);
        }
    }

    // Active row/column highlight band
    if (state.isRowActive) {
        const int ry = startY + state.activeRow * cellSizeY;
        state.canvas.FillRect(startX, ry, gridW, cellSizeY, 0x0F0F1E);
        state.canvas.FillRect(startX, ry, gridW, 1, COL_HIGHLIGHT);
        state.canvas.FillRect(startX, ry + cellSizeY, gridW, 1, COL_HIGHLIGHT);
    }
    else {
        const int cx = startX + state.activeCol * cellSizeX;
        state.canvas.FillRect(cx, startY, cellSizeX, gridH, 0x1E0A0F);
        state.canvas.FillRect(cx, startY, 1, gridH, COL_HIGHLIGHT);
        state.canvas.FillRect(cx + cellSizeX, startY, 1, gridH, COL_HIGHLIGHT);
    }

    // Cells + Hex text via GlyphAtlas
    const int textOffsetX = (cellSizeX - (cWidth * 2)) / 2;
    const int textOffsetY = (cellSizeY - cHeight) / 2;

    for (int r = 0; r < state.hexRows; r++) {
        const int cellY = startY + r * cellSizeY;
        const int tY = cellY + textOffsetY;
        for (int c = 0; c < state.hexCols; c++) {
            const int idx = r * state.hexCols + c;
            const int cellX = startX + c * cellSizeX;

            if (Rand() % 1000 > 980) {
                state.hexGrid[idx] = static_cast<uint8_t>(Rand() % 12);
            }

            const char* code = GRID_CODES[state.hexGrid[idx]];
            const int g0 = code[0] - ' ';
            const int g1 = code[1] - ' ';
            const int tX = cellX + textOffsetX;

            const bool isActiveCell = (r == state.activeRow && c == state.activeCol);
            const bool isInTrack = ((state.isRowActive && r == state.activeRow) || (!state.isRowActive && c == state.activeCol));

            if (isActiveCell) {
                state.canvas.FillRect(cellX + 2, cellY + 2, cellSizeX - 4, cellSizeY - 4, 0xB4FFFF);
                state.canvas.FillRect(cellX + 5, cellY + 5, 10, 1, COL_HIGHLIGHT);
                state.canvas.FillRect(cellX + 5, cellY + 5, 1, 10, COL_HIGHLIGHT);
                state.atlas.DrawBlend(state.canvas, tX, tY, g0, 0x000000);
                state.atlas.DrawBlend(state.canvas, tX + cWidth, tY, g1, 0x000000);
            }
            else if (isInTrack) {
                state.atlas.DrawBlend(state.canvas, tX, tY, g0, 0xFF5A5A);
                state.atlas.DrawBlend(state.canvas, tX + cWidth, tY, g1, 0xFF5A5A);
            }
            else {
                uint32_t textCol = (Rand() % 1000 > 990) ? 0xC8FFFF : 0x006EBE;
                state.atlas.Draw(state.canvas, tX, tY, g0, textCol);
                state.atlas.Draw(state.canvas, tX + cWidth, tY, g1, textCol);
            }
        }
    }

    state.canvas.End(memDC);
}

REGISTER_SCREENSAVER(
    8,
    L"Grid",
    "grid",
    { "grid" },
    WRAP_LEGACY(RenderGrid),
    {}
);
