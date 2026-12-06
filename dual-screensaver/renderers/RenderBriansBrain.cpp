#include "framework.h"
#include "ScreensaverRegistry.h"
#include "ScreenData.h"
#include "PixelCanvas.h"
#include <algorithm>
#include "Random.h"

// States
static const unsigned char BB_OFF    = 0;
static const unsigned char BB_FIRE   = 1;
static const unsigned char BB_DYING  = 2;

// Pixel colours (BGRA in memory, but StretchDIBits treats as RGB)
static const uint32_t COL_OFF   = 0xFF000000;
static const uint32_t COL_FIRE  = 0xFFFFFFFF; // white
static const uint32_t COL_DYING = 0xFF2244AA; // blue

static const int BB_CELL = 3; // pixels per cell

void RenderBriansBrain(const Frame& frame, ScreenData* data) {
    const int width = frame.width;
    const int height = frame.height;
    if (width <= 0 || height <= 0) return;

    int cols = width  / BB_CELL;
    int rows = height / BB_CELL;
    if (cols <= 0 || rows <= 0) return;

    const int stride = cols + 2;
    const int gridSz = stride * (rows + 2);
    const int pxSz = cols * rows;

    if (data->cols != cols || data->rows != rows || data->stride != stride || (int)data->grid.size() != gridSz) {
        data->cols = cols;
        data->rows = rows;
        data->stride = stride;
        data->grid.assign(gridSz, BB_OFF);
        data->nextGrid.assign(gridSz, BB_OFF);
        data->pixels.assign(pxSz, COL_OFF);
        for (int y = 1; y <= rows; y++) {
            for (int x = 1; x <= cols; x++) {
                data->grid[y * stride + x] = (Rand() % 4 == 0) ? BB_FIRE : BB_OFF;
            }
        }
    }

    const unsigned char* g = data->grid.data();
    unsigned char* next = data->nextGrid.data();
    uint32_t* px = data->pixels.data();

    int aliveCount = 0;
    for (int y = 1; y <= rows; y++) {
        int idx = y * stride + 1;
        uint32_t* pxRow = px + (y - 1) * cols;
        for (int x = 0; x < cols; x++, idx++) {
            const unsigned char st = g[idx];
            unsigned char ns;
            uint32_t col;

            if (st == BB_FIRE) {
                ns = BB_DYING;
                col = COL_DYING;
            } else if (st == BB_DYING) {
                ns = BB_OFF;
                col = COL_OFF;
            } else {
                const int cnt =
                    (g[idx - stride - 1] == BB_FIRE) + (g[idx - stride] == BB_FIRE) + (g[idx - stride + 1] == BB_FIRE) +
                    (g[idx - 1] == BB_FIRE) + (g[idx + 1] == BB_FIRE) +
                    (g[idx + stride - 1] == BB_FIRE) + (g[idx + stride] == BB_FIRE) + (g[idx + stride + 1] == BB_FIRE);
                if (cnt == 2) {
                    ns = BB_FIRE;
                    col = COL_FIRE;
                    aliveCount++;
                } else {
                    ns = BB_OFF;
                    col = COL_OFF;
                }
            }

            next[idx] = ns;
            pxRow[x] = col;
        }
    }
    data->grid.swap(data->nextGrid);

    if (aliveCount < 8) {
        for (int y = 1; y <= rows; y++) {
            for (int x = 1; x <= cols; x++) {
                data->grid[y * stride + x] = (Rand() % 4 == 0) ? BB_FIRE : BB_OFF;
            }
        }
        data->pixels.assign(pxSz, COL_OFF);
    }

    PresentScaledPixels(frame, 0, 0, cols * BB_CELL, rows * BB_CELL, data->pixels.data(), cols, rows);
}

REGISTER_SCREENSAVER(18, L"Brian's Brain", "brain", { "brain", "brian" }, WRAP_FRAME(RenderBriansBrain), {});
