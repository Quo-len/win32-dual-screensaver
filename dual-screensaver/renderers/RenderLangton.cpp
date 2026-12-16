#include "ScreensaverRegistry.h"
#include "ScreenData.h"
#include "PixelCanvas.h"
#include "../settings/AntSettings.h"
#include <vector>
#include <cstdlib> // For Rand()
#include "Random.h"

struct AntState {
    int x, y;
    int dir;
    unsigned int color; // Track individual color for each ant
};

struct LangtonState {
    int antCols = 0;
    int antRows = 0;
    std::vector<AntState> ants;
    std::vector<unsigned char> antGrid;
};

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

    PresentScaledPixels(frame, 0, 0, cols * cellSize, rows * cellSize, data->pixels.data(), cols, rows);
}

REGISTER_SCREENSAVER(
    16,
    L"Langton's Ant",
    "ant",
    { "ant", "langton" },
    WRAP_FRAME(RenderLangton),
    GetAntSettings(),
    false,
    false,
    &g_AntTransparent,
    OverlayKey::Solid
);