#include "ScreensaverRegistry.h"
#include "ScreenData.h"
#include "PixelCanvas.h"
#include "../settings/AntSettings.h"
#include <algorithm>
#include <vector>
#include <cstdlib> // For Rand()
#include "Random.h"

struct AntState {
    int x, y;
    int dir;
    unsigned int color; // Track individual color for each ant
};

// Cells are redrawn in square tiles of this many cells, only where an ant changed one.
constexpr int TILE_CELLS = 32;

struct LangtonState {
    int antCols = 0;
    int antRows = 0;
    std::vector<AntState> ants;
    std::vector<unsigned char> antGrid;
    int tilesX = 0;
    std::vector<unsigned char> tileDirty;
    bool drawn = false;
};

// Copies the cells of tile (tx, ty) to the frame, each as a cellSize x cellSize block.
static void PresentTile(const Frame& frame, const LangtonState& state, const std::vector<uint32_t>& cells,
                 int tx, int ty, int cellSize) {
    const int cx1 = (std::min)(state.antCols, (tx + 1) * TILE_CELLS);
    const int cy1 = (std::min)(state.antRows, (ty + 1) * TILE_CELLS);
    for (int cy = ty * TILE_CELLS; cy < cy1; ++cy) {
        const uint32_t* src = cells.data() + static_cast<size_t>(cy) * state.antCols;
        for (int dy = 0; dy < cellSize; ++dy) {
            uint32_t* dst = frame.Row(cy * cellSize + dy);
            for (int cx = tx * TILE_CELLS; cx < cx1; ++cx) {
                std::fill_n(dst + cx * cellSize, cellSize, src[cx]);
            }
        }
    }
}

void RenderLangton(const Frame& frame, ScreenData* data) {
    const int width = frame.width;
    const int height = frame.height;
    auto& state = data->GetCustomState<LangtonState>(16);

    int cellSize = 2;
    int cols = width / cellSize;
    int rows = height / cellSize;

    if (cols <= 0 || rows <= 0) return;

    // Initialization block
    if (state.antCols != cols || state.antRows != rows) {
        state.antCols = cols;
        state.antRows = rows;
        state.antGrid.assign(cols * rows, 0);
        data->pixels.assign(cols * rows, 0xFF000000); // Black Background
        state.tilesX = (cols + TILE_CELLS - 1) / TILE_CELLS;
        state.tileDirty.assign(static_cast<size_t>(state.tilesX) * ((rows + TILE_CELLS - 1) / TILE_CELLS), 0);
        state.drawn = false;
        state.ants.clear();

        for (int i = 0; i < g_AntCount; i++) {
            // Random placement anywhere on the screen
            int rx = Rand() % cols;
            int ry = Rand() % rows;
            int rdir = Rand() % 4;

            // Generate a random bright color for this specific ant
            unsigned char r = (Rand() % 156) + 100;
            unsigned char g = (Rand() % 156) + 100;
            unsigned char b = (Rand() % 156) + 100;
            unsigned int antColor = 0xFF000000 | (r << 16) | (g << 8) | b;

            state.ants.push_back({ rx, ry, rdir, antColor });
        }
    }

    // Update block
    for (int step = 0; step < g_AntSpeed; step++) {
        for (auto& ant : state.ants) {
            // Wrap around screen edges
            if (ant.x < 0) ant.x += cols;
            if (ant.x >= cols) ant.x -= cols;
            if (ant.y < 0) ant.y += rows;
            if (ant.y >= rows) ant.y -= rows;

            int idx = ant.y * cols + ant.x;
            unsigned char cellState = state.antGrid[idx];
            state.tileDirty[static_cast<size_t>(ant.y / TILE_CELLS) * state.tilesX + ant.x / TILE_CELLS] = 1;

            if (cellState == 0) {
                ant.dir = (ant.dir + 1) % 4;
                state.antGrid[idx] = 1;
                data->pixels[idx] = ant.color; // Drop this specific ant's color
            }
            else {
                ant.dir = (ant.dir + 3) % 4;
                state.antGrid[idx] = 0;
                data->pixels[idx] = 0xFF000000;
            }

            // Move forward
            if (ant.dir == 0) ant.y--;
            else if (ant.dir == 1) ant.x++;
            else if (ant.dir == 2) ant.y++;
            else if (ant.dir == 3) ant.x--;
        }
    }

    if (data->fullRedraw || !state.drawn) {
        ClearFrame(frame, frame.Bounds());
        PresentScaledPixels(frame, 0, 0, cols * cellSize, rows * cellSize, data->pixels.data(), cols, rows);
        std::fill(state.tileDirty.begin(), state.tileDirty.end(), 0);
        state.drawn = true;
        return;
    }
    data->MarkClean();
    const int tileSize = TILE_CELLS * cellSize;
    for (size_t t = 0; t < state.tileDirty.size(); ++t) {
        if (!state.tileDirty[t]) continue;
        state.tileDirty[t] = 0;
        const int tx = static_cast<int>(t) % state.tilesX;
        const int ty = static_cast<int>(t) / state.tilesX;
        PresentTile(frame, state, data->pixels, tx, ty, cellSize);
        data->MarkDirty({ tx * tileSize, ty * tileSize,
                          (std::min)(cols * cellSize, (tx + 1) * tileSize), (std::min)(rows * cellSize, (ty + 1) * tileSize) });
    }
}

REGISTER_SCREENSAVER(
    16,
    L"Langton's Ant",
    "ant",
    { "ant", "langton" },
    WRAP_FRAME(RenderLangton),
    GetAntSettings(),
    true,
    false,
    &g_AntTransparent,
    OverlayKey::Solid
);