#include "ScreensaverRegistry.h"
#include "Color.h"
#include <cstdint>
#include "ScreenData.h"
#include "PixelCanvas.h"
#include "settings/BonsaiSettings.h"
#include "GlyphAtlas.h"
#include <vector>
#include <cmath>
#include <cstdlib>
#include <algorithm>
#include <atomic>
#include "Random.h"
#include "Clock.h"

// --- Color Constants & Palettes ---
static const ColorRef COL_BOX        = RgbRef(200, 200, 200);
static const ColorRef COL_SOIL       = RgbRef(0, 200, 0);
static const ColorRef COL_TREE_BASE  = RgbRef(255, 255, 0);

// Rich vibrant green moss/soil palette for pot surface
static const ColorRef PAL_SOIL[] = {
    RgbRef(0, 180, 0),     // Vibrant grass green
    RgbRef(0, 220, 50),    // Bright fresh moss
    RgbRef(30, 240, 60),   // Vivid lime/spring highlight
    RgbRef(0, 150, 0),     // Deep moss green
    RgbRef(40, 210, 70),   // Lush foliage green
    RgbRef(0, 245, 120)    // Bright terminal spring green
};

// Foliage Theme Palettes (Classic Spring, Sakura, Autumn, Ginkgo)
static const ColorRef PAL_SPRING[] = {
    RgbRef(0, 160, 0), RgbRef(0, 210, 0), RgbRef(30, 240, 50), RgbRef(0, 120, 0)
};
static const ColorRef PAL_SAKURA[] = {
    RgbRef(255, 182, 193), RgbRef(255, 135, 180), RgbRef(255, 220, 235), RgbRef(255, 105, 160)
};
static const ColorRef PAL_AUTUMN[] = {
    RgbRef(230, 60, 30), RgbRef(255, 130, 20), RgbRef(245, 190, 40), RgbRef(190, 40, 25)
};
static const ColorRef PAL_GINKGO[] = {
    RgbRef(255, 215, 0), RgbRef(240, 175, 20), RgbRef(255, 240, 120), RgbRef(215, 150, 15)
};

static const char BRANCH_CHARS[] = "~;:=";
static const char LEAF_CHARS[]   = "&%#@";

// Math Helpers matching Python random.normalvariate and uniform
static float RandNormal(float mean, float stdDev) {
    float u1 = ((float)Rand() + 1.0f) / ((float)DS_RAND_MAX + 1.0f);
    float u2 = ((float)Rand() + 1.0f) / ((float)DS_RAND_MAX + 1.0f);
    float z0 = sqrtf(-2.0f * logf(u1)) * cosf(6.2831853f * u2);
    return mean + z0 * stdDev;
}

static float RandUniform(float minVal, float maxVal) {
    return minVal + ((float)Rand() / (float)DS_RAND_MAX) * (maxVal - minVal);
}

// Random color with each channel in [base, base + range), drawn red first, then green, then blue.
static ColorRef RandomRef(int rBase, int rRange, int gBase, int gRange, int bBase, int bRange) {
    const int r = rBase + Rand() % rRange;
    const int g = gBase + Rand() % gRange;
    const int b = bRange > 0 ? bBase + Rand() % bRange : bBase;
    return RgbRef(r, g, b);
}

static ColorRef GetBarkColor(int theme) {
    switch (theme) {
        case 1: // Sakura
            return RandomRef(160, 50, 110, 50, 60, 40);
        case 2: // Autumn
            return RandomRef(170, 50, 100, 50, 30, 40);
        case 3: // Ginkgo
            return RandomRef(160, 40, 130, 40, 70, 40);
        case 0: // Classic Spring Green (matching Python BRANCH_COLOUR range: 200..255, 150..255, 0)
        default:
            return RandomRef(200, 56, 150, 106, 0, 0);
    }
}

static ColorRef GetLeafColor(int theme) {
    switch (theme) {
        case 1: return PAL_SAKURA[Rand() % 4];
        case 2: return PAL_AUTUMN[Rand() % 4];
        case 3: return PAL_GINKGO[Rand() % 4];
        case 0: // Classic Green matching Python: (0, randint(75, 255), 0)
        default:
            return RgbRef(0, 75 + Rand() % 181, 0);
    }
}

struct BonsaiCell {
    char ch = ' ';
    ColorRef color = 0;
};

struct BonsaiDrawCell {
    int x;
    int y;
    char ch;
    ColorRef color;
};

struct BonsaiPetal {
    float x, y;
    float vx, vy;
    float phase;
    char ch;
    ColorRef color;
};

struct BonsaiOptions {
    int type = 0; // 0: Classic, 1: Fibonacci, 2: OffsetFib, 3: RandomOffsetFib
    int num_layers = 8;
    float initial_len = 15.0f;
    float angle_mean = 40.0f * (3.14159265f / 180.0f);
    int leaf_len = 4;
    int theme = 0;
};

struct BonsaiState {
    bool initialized = false;
    uint32_t lastTick = 0;
    int widthInChars = 0;
    int heightInChars = 0;
    int state = 0; // 0: growing, 1: mature/petals, 2: renew
    uint32_t stateStartTime = 0;
    int treeType = 0;
    int theme = 0;
    std::vector<BonsaiCell> grid;
    std::vector<BonsaiDrawCell> drawQueue;
    size_t drawIndex = 0;
    std::vector<BonsaiPetal> petals;
    std::vector<IPoint> leaves;
    GlyphAtlas atlas;
    FontSpec atlasFont;
    PixelCanvas canvas;
};

// Generator Context for procedural Python tree models
struct GeneratorContext {
    BonsaiOptions options;
    int cols = 80;
    int rows = 25;
    std::vector<std::vector<int>> branch_nums;
    std::vector<BonsaiDrawCell> queue;
    std::vector<IPoint> leaves;

    void RecordCell(int x, int y, char ch, ColorRef col) {
        if (x >= 0 && x < cols && y >= 0 && y < rows) {
            BonsaiDrawCell dc;
            dc.x = x;
            dc.y = y;
            dc.ch = ch;
            dc.color = col;
            queue.push_back(dc);
        }
    }

    void ConstrainBranch(float x, float y, float& length, float& theta) {
        // Enforce that branches gracefully stay within the display without flat-cutting
        float max_plane_y = ((float)rows - 3.0f) * 2.0f; // Headroom for canopy dome
        float target_y = y + length * cosf(theta);

        if (target_y > max_plane_y) {
            // Rather than hard-truncating into an unnatural flat line,
            // gracefully arch the branch outward horizontally like a natural bonsai
            float sign = (sinf(theta) >= 0.0f) ? 1.0f : -1.0f;
            theta = theta + sign * 0.45f;
            float avail_y = (std::max)(1.0f, max_plane_y - y);
            if (cosf(theta) > 0.1f) {
                length = (std::min)(length, avail_y / cosf(theta));
            } else {
                length *= 0.85f;
            }
        }

        // Horizontal screen boundaries: [3, cols - 4]
        float target_x = x + length * sinf(theta);
        if (target_x < 3.0f) {
            if (sinf(theta) < 0.0f) {
                theta = fabsf(theta) * 0.4f; // Deflect back toward center
                float avail = x - 3.0f;
                if (avail > 0.0f) length = (std::min)(length, avail * 1.5f);
            }
        } else if (target_x > (float)cols - 4.0f) {
            if (sinf(theta) > 0.0f) {
                theta = -fabsf(theta) * 0.4f; // Deflect back toward center
                float avail = (float)cols - 4.0f - x;
                if (avail > 0.0f) length = (std::min)(length, avail * 1.5f);
            }
        }
    }

    void DrawLine(float x1, float y1, float x2, float y2, int width) {
        if (width < 1) width = 1;
        bool is_vertical = (fabsf(x1 - x2) < 0.0001f);
        float m = 0.0f, c = 0.0f;
        if (is_vertical) {
            c = x1;
        } else {
            m = (y2 - y1) / (x2 - x1);
            c = y1 - m * x1;
        }

        // Python get_line_char: upper = 60 deg, lower = 30 deg
        char line_char = '|';
        if (is_vertical) {
            line_char = '|';
        } else {
            float theta = atanf(m);
            float upper = 1.5707963f * (2.0f / 3.0f);
            float lower = 1.5707963f * (1.0f / 3.0f);
            if (fabsf(theta) > upper) line_char = '|';
            else if (fabsf(theta) < lower) line_char = '_';
            else if (theta > 0.0f) line_char = '/';
            else line_char = '\\';
        }

        bool is_steep = is_vertical || (fabsf(m) >= 1.0f);

        if (is_steep) {
            int start_row = (int)roundf((float)rows - y1 / 2.0f);
            int end_row   = (int)roundf((float)rows - y2 / 2.0f);
            int step = (end_row >= start_row) ? 1 : -1;

            for (int r = start_row; r != end_row + step; r += step) {
                if (r < 0 || r >= rows) continue;
                float plane_y = ((float)rows - (float)r) * 2.0f;
                float desired_x = is_vertical ? c : ((plane_y - c) / m);

                int cx = (int)roundf(desired_x);
                for (int w = 0; w < width; ++w) {
                    int col = cx;
                    if (width == 2) {
                        col = (w == 0) ? (int)floorf(desired_x) : (int)ceilf(desired_x);
                        if (col == cx && w == 1) col++;
                    } else if (width > 2) {
                        col = cx - width / 2 + w;
                    }

                    if (col >= 0 && col < cols) {
                        char ch = ((Rand() % 100) < 30) ? BRANCH_CHARS[Rand() % 4] : line_char;
                        ColorRef colr = GetBarkColor(options.theme);
                        RecordCell(col, r, ch, colr);
                    }
                }
            }
        } else {
            int start_col = (int)roundf(x1);
            int end_col   = (int)roundf(x2);
            int step = (end_col >= start_col) ? 1 : -1;

            // Terminal fonts are ~2x taller than wide. Scale shallow vertical row thickness
            // so horizontal branches don't visually dwarf the vertical trunk.
            int eff_width = (width > 1) ? ((width + 1) / 2) : 1;

            for (int col = start_col; col != end_col + step; col += step) {
                if (col < 0 || col >= cols) continue;
                float plane_x = (float)col;
                float desired_y = m * plane_x + c;
                float desired_row = (float)rows - desired_y / 2.0f;

                int ry = (int)roundf(desired_row);
                for (int w = 0; w < eff_width; ++w) {
                    int r = ry;
                    if (eff_width == 2) {
                        r = (w == 0) ? (int)floorf(desired_row) : (int)ceilf(desired_row);
                        if (r == ry && w == 1) r++;
                    } else if (eff_width > 2) {
                        r = ry - eff_width / 2 + w;
                    }

                    if (r >= 0 && r < rows) {
                        char ch = ((Rand() % 100) < 30) ? BRANCH_CHARS[Rand() % 4] : line_char;
                        ColorRef colr = GetBarkColor(options.theme);
                        RecordCell(col, r, ch, colr);
                    }
                }
            }
        }
    }

    void GenerateLeaves(float branch_x, float branch_y) {
        // Python Leaves.draw(): 4 leaves per cluster with downward gravity droop
        for (int l = 0; l < 4; ++l) {
            float vx = RandUniform(-1.0f, 1.0f);
            float vy = RandUniform(-1.0f, 1.0f);
            float mag = sqrtf(vx * vx + vy * vy);
            if (mag > 0.001f) { vx /= mag; vy /= mag; }
            else { vx = 0.0f; vy = 1.0f; }

            float px = branch_x;
            float py = branch_y;
            float gx = 0.0f;
            float gy = -1.0f; // Gravity pulling downward in plane

            for (int i = 0; i < options.leaf_len; ++i) {
                px += vx;
                py += vy;

                int sc_x = (int)roundf(px);
                int sc_y = (int)roundf((float)rows - py / 2.0f);

                // Ensure foliage stays within screen grid
                if (sc_x >= 0 && sc_x < cols && sc_y >= 0 && sc_y < rows - 4) {
                    char ch = LEAF_CHARS[Rand() % 4];
                    ColorRef col = GetLeafColor(options.theme);
                    RecordCell(sc_x, sc_y, ch, col);

                    IPoint pt = { sc_x, sc_y };
                    leaves.push_back(pt);
                }

                float weight = (float)i / (float)options.leaf_len;
                vx += gx * weight;
                vy += gy * weight;
            }
        }
    }
};

// Type 0: ClassicTree
static void GenerateClassicBranch(GeneratorContext& ctx, float x, float y, int layer, float length, int width, float theta) {
    if (layer >= ctx.options.num_layers) {
        ctx.GenerateLeaves(x, y);
        return;
    }

    ctx.ConstrainBranch(x, y, length, theta);

    float end_x = x + length * sinf(theta);
    float end_y = y + length * cosf(theta);

    ctx.DrawLine(x, y, end_x, end_y, width);

    int sign = 1;
    int num_branches = (int)roundf(RandNormal(2.0f, 0.5f));
    if (num_branches < 0) num_branches = 0;

    float step = (num_branches != 0) ? (length / (float)num_branches) : 0.0f;
    int new_width = (std::max)(1, width - 1);
    float new_length = length * 0.75f;
    float angle_std = 8.0f * (3.14159265f / 180.0f);

    for (int i = 0; i < num_branches; ++i) {
        float dist_up = (float)(i + 1) * step;
        float new_theta = theta + (float)sign * RandNormal(ctx.options.angle_mean, angle_std);
        float bx = x + dist_up * sinf(theta);
        float by = y + dist_up * cosf(theta);

        GenerateClassicBranch(ctx, bx, by, layer + 1, new_length, new_width, new_theta);
        sign = -sign;
    }
}

// Types 1, 2, 3: Fibonacci, Offset Fibonacci, Random Offset Fibonacci
static void GenerateFibBranch(GeneratorContext& ctx, float x, float y, int layer_inx, int branch_inx, float length, int width, float theta) {
    if (layer_inx > ctx.options.num_layers) {
        ctx.GenerateLeaves(x, y);
        return;
    }

    ctx.ConstrainBranch(x, y, length, theta);

    float end_x = x + length * sinf(theta);
    float end_y = y + length * cosf(theta);

    ctx.DrawLine(x, y, end_x, end_y, width);

    int num_branches = 1;
    if (layer_inx < (int)ctx.branch_nums.size()) {
        int idx = branch_inx % (int)ctx.branch_nums[layer_inx].size();
        num_branches = ctx.branch_nums[layer_inx][idx];
    }

    int new_width = (std::max)(1, width - 1);
    float new_length = length * 0.75f;
    float angle_std = 8.0f * (3.14159265f / 180.0f);
    int sign = 1;

    if (ctx.options.type == 1) {
        // Type 1: FibonacciTree - branches grow from the TIP of parent
        for (int i = 0; i < num_branches; ++i) {
            float angle = RandNormal(ctx.options.angle_mean, angle_std);
            float new_theta = theta + (float)sign * angle;
            GenerateFibBranch(ctx, end_x, end_y, layer_inx + 1, branch_inx + i, new_length, new_width, new_theta);
            sign = -sign;
        }
    } else if (ctx.options.type == 2) {
        // Type 2: OffsetFibTree - branches linearly distributed along parent
        float step = (num_branches != 0) ? (length / (float)num_branches) : 0.0f;
        for (int i = 0; i < num_branches; ++i) {
            float dist_up = (float)(i + 1) * step;
            float angle = RandNormal(ctx.options.angle_mean, angle_std);
            float new_theta = theta + (float)sign * angle;
            float bx = x + dist_up * sinf(theta);
            float by = y + dist_up * cosf(theta);
            GenerateFibBranch(ctx, bx, by, layer_inx + 1, branch_inx + i, new_length, new_width, new_theta);
            sign = -sign;
        }
    } else if (ctx.options.type == 3) {
        // Type 3: RandomOffsetFibTree - branches randomly placed along parent or at end
        bool need_leaves = true;
        for (int i = 0; i < num_branches; ++i) {
            bool grow_at_end = (((float)Rand() / (float)DS_RAND_MAX) < 0.5f);
            float dist_up;
            if (grow_at_end) {
                need_leaves = false;
                dist_up = length;
            } else {
                dist_up = RandUniform(length * 0.3f, length * 0.9f);
            }
            float angle = RandNormal(ctx.options.angle_mean, angle_std);
            float new_theta = theta + (float)sign * angle;
            float bx = x + dist_up * sinf(theta);
            float by = y + dist_up * cosf(theta);
            GenerateFibBranch(ctx, bx, by, layer_inx + 1, branch_inx + i, new_length, new_width, new_theta);
            sign = -sign;
        }
        if (need_leaves) {
            ctx.GenerateLeaves(end_x, end_y);
        }
    }
}

// Generate Fibonacci branch allocation matrix (Python FibonacciTree.generate_branch_nums)
static std::vector<std::vector<int>> GenerateBranchNumsMatrix(int layers) {
    std::vector<int> fib = { 1, 1 };
    for (int i = 0; i < layers + 2; ++i) {
        fib.push_back(fib[fib.size() - 1] + fib[fib.size() - 2]);
    }

    std::vector<std::vector<int>> branch_nums = { { 1 } };
    for (int i = 0; i < layers; ++i) {
        int num_branches = fib[i + 2];
        int num_parents = 0;
        for (int n : branch_nums.back()) num_parents += n;
        if (num_parents <= 0) num_parents = 1;

        int base = num_branches / num_parents;
        int diff = num_branches - base * num_parents;
        std::vector<int> current_nums;
        current_nums.reserve(num_parents);
        for (int x = 0; x < num_parents; ++x) {
            current_nums.push_back((x < diff) ? (base + 1) : base);
        }
        // Shuffle
        for (int j = (int)current_nums.size() - 1; j > 0; --j) {
            int k = Rand() % (j + 1);
            std::swap(current_nums[j], current_nums[k]);
        }
        branch_nums.push_back(current_nums);
    }
    return branch_nums;
}

// Shared between monitors so the two screens pick different trees; monitors render on separate threads.
static std::atomic<int> s_primaryBonsaiType{ -1 };
static std::atomic<int> s_primaryBonsaiTheme{ -1 };
static std::atomic<int> s_secondaryBonsaiType{ -1 };
static std::atomic<int> s_secondaryBonsaiTheme{ -1 };

static void StartNewBonsai(BonsaiState& s, int cols, int rows, bool isPrimary) {
    s.widthInChars = cols;
    s.heightInChars = rows;
    s.grid.assign(cols * rows, BonsaiCell());
    s.drawQueue.clear();
    s.drawIndex = 0;
    s.petals.clear();
    s.leaves.clear();

    // Determine tree type according to settings and enabled pool
    if (g_BonsaiType >= 0 && g_BonsaiType <= 3) {
        s.treeType = g_BonsaiType;
    } else {
        std::vector<int> pool;
        if (g_BonsaiTypeClassic) pool.push_back(0);
        if (g_BonsaiTypeFibonacci) pool.push_back(1);
        if (g_BonsaiTypeOffsetFib) pool.push_back(2);
        if (g_BonsaiTypeRndOffsetFib) pool.push_back(3);
        if (pool.empty()) {
            for (int i = 0; i < 4; ++i) pool.push_back(i);
        }

        // On dual screens, avoid picking the same tree type as the other monitor
        int otherType = isPrimary ? s_secondaryBonsaiType.load() : s_primaryBonsaiType.load();
        if (pool.size() > 1 && otherType >= 0) {
            std::vector<int> filtered;
            for (int t : pool) {
                if (t != otherType) filtered.push_back(t);
            }
            if (!filtered.empty()) {
                s.treeType = filtered[Rand() % filtered.size()];
            } else {
                s.treeType = pool[Rand() % pool.size()];
            }
        } else {
            s.treeType = pool[Rand() % pool.size()];
        }
    }

    if (isPrimary) s_primaryBonsaiType = s.treeType;
    else s_secondaryBonsaiType = s.treeType;

    // Random theme: 0=Classic Spring, 1=Sakura, 2=Autumn, 3=Ginkgo
    // Ensure both screens have contrasting seasonal color themes
    int otherTheme = isPrimary ? s_secondaryBonsaiTheme.load() : s_primaryBonsaiTheme.load();
    if (otherTheme >= 0) {
        s.theme = (otherTheme + 1 + (Rand() % 3)) % 4;
    } else {
        s.theme = Rand() % 4;
    }

    if (isPrimary) s_primaryBonsaiTheme = s.theme;
    else s_secondaryBonsaiTheme = s.theme;

    auto putGridCell = [&](int x, int y, char c, ColorRef col) {
        if (x >= 0 && x < cols && y >= 0 && y < rows) {
            s.grid[y * cols + x].ch = c;
            s.grid[y * cols + x].color = col;
        }
    };

    // 1. Draw Pot / Box (matching cbonsai base art, with detailed green moss/soil)
    int pot_row = rows - 4;
    int root_inx1 = pot_row;
    int root_inx2 = cols / 2;

    int pot_width = 31;
    if (cols < 35) {
        pot_width = (std::max)(17, cols - 4);
        if (pot_width % 2 == 0) pot_width--;
    }

    int dirt_len = (pot_width - 9) / 2; // 11 when pot_width == 31
    int left_col = root_inx2 - (dirt_len + 4);
    int right_col = root_inx2 + (dirt_len + 4);

    // Row 0: Pot rim, detailed textured green soil/moss, and tree trunk anchor
    putGridCell(left_col, root_inx1, ':', COL_BOX);
    putGridCell(right_col, root_inx1, ':', COL_BOX);

    // Detailed soil texture with natural mix of ground, grains, and mounds in lush green tones
    static const char SOIL_TEXTURE[] = "____~~~--..,";
    for (int x = left_col + 1; x < root_inx2 - 3; ++x) {
        char ch = SOIL_TEXTURE[Rand() % (sizeof(SOIL_TEXTURE) - 1)];
        if ((Rand() % 100) < 5) ch = '*';
        ColorRef col = PAL_SOIL[Rand() % (sizeof(PAL_SOIL) / sizeof(PAL_SOIL[0]))];
        putGridCell(x, root_inx1, ch, col);
    }
    for (int x = root_inx2 + 4; x < right_col; ++x) {
        char ch = SOIL_TEXTURE[Rand() % (sizeof(SOIL_TEXTURE) - 1)];
        if ((Rand() % 100) < 5) ch = '*';
        ColorRef col = PAL_SOIL[Rand() % (sizeof(PAL_SOIL) / sizeof(PAL_SOIL[0]))];
        putGridCell(x, root_inx1, ch, col);
    }

    // Trunk base anchor: "./~~~\." matching cbonsai wood color
    static const char BASE_ANCHOR[] = "./~~~\\.";
    ColorRef barkCol = GetBarkColor(s.theme);
    for (int k = 0; k < 7; ++k) {
        putGridCell(root_inx2 - 3 + k, root_inx1, BASE_ANCHOR[k], barkCol);
    }

    // Row 1: Pot upper bowl walls (" \                           / ")
    putGridCell(left_col + 1, root_inx1 + 1, '\\', COL_BOX);
    putGridCell(right_col - 1, root_inx1 + 1, '/', COL_BOX);

    // Row 2: Pot lower bowl walls and bottom rim ("  \_________________________/ ")
    putGridCell(left_col + 2, root_inx1 + 2, '\\', COL_BOX);
    for (int x = left_col + 3; x <= right_col - 3; ++x) {
        putGridCell(x, root_inx1 + 2, '_', COL_BOX);
    }
    putGridCell(right_col - 2, root_inx1 + 2, '/', COL_BOX);

    // Row 3: Pot feet ("  (_)                     (_) ")
    putGridCell(left_col + 2, root_inx1 + 3, '(', COL_BOX);
    putGridCell(left_col + 3, root_inx1 + 3, '_', COL_BOX);
    putGridCell(left_col + 4, root_inx1 + 3, ')', COL_BOX);

    putGridCell(right_col - 4, root_inx1 + 3, '(', COL_BOX);
    putGridCell(right_col - 3, root_inx1 + 3, '_', COL_BOX);
    putGridCell(right_col - 2, root_inx1 + 3, ')', COL_BOX);

    // 2. Procedural Tree Generation & Scale Calibration
    GeneratorContext ctx;
    ctx.cols = cols;
    ctx.rows = rows;
    ctx.options.type = s.treeType;
    ctx.options.theme = s.theme;
    ctx.options.num_layers = (std::max)(1, (std::min)(20, g_BonsaiLayers));
    ctx.options.angle_mean = (float)g_BonsaiAngle * (3.14159265f / 180.0f);
    ctx.options.leaf_len = (std::max)(1, (std::min)(50, g_BonsaiLeafLen));

    // Allow initial_len to scale so the tree comfortably fills the monitor height and width
    float root_y = 8.0f; // Plane Y corresponding to pot_row
    float max_plane_height = ((float)rows - 2.5f) * 2.0f - root_y;
    float max_len_by_height = (max_plane_height - 4.0f) / 1.8f;
    float max_len_by_width  = (((float)cols / 2.0f) - 4.0f) / 1.2f;

    float initial_len = (float)g_BonsaiStartLen;
    initial_len = (std::min)({ initial_len, max_len_by_height, max_len_by_width });
    if (initial_len < 4.0f) initial_len = 4.0f;
    ctx.options.initial_len = initial_len;

    int initial_width = (std::max)(2, (std::min)(4, (int)roundf(initial_len / 9.0f)));

    float angle_std = 8.0f * (3.14159265f / 180.0f);
    float initial_angle = RandNormal(0.0f, angle_std);

    // Execute tree generation according to selected type
    float root_x = (float)root_inx2;
    if (s.treeType == 0) {
        GenerateClassicBranch(ctx, root_x, root_y, 1, initial_len, initial_width, initial_angle);
    } else {
        ctx.branch_nums = GenerateBranchNumsMatrix(ctx.options.num_layers);
        GenerateFibBranch(ctx, root_x, root_y, 1, 0, initial_len, initial_width, initial_angle);
    }

    s.drawQueue = std::move(ctx.queue);
    s.leaves = std::move(ctx.leaves);

    s.state = 0; // Growing phase
    s.stateStartTime = NowMs32();
    s.lastTick = NowMs32();
    s.initialized = true;
}

void RenderBonsai(const Frame& frame, ScreenData* data) {
    const int width = frame.width;
    const int height = frame.height;
    auto& s = data->GetCustomState<BonsaiState>(25);


    const FontMetrics fm = MeasureFont(data->termFont);
    int cW = fm.charWidth;
    int cH = fm.height;
    if (cW <= 0) cW = 8;
    if (cH <= 0) cH = 16;

    // Over the desktop the pot stands on the taskbar instead of hiding behind it: the rows
    // move down by the pixels left over under the last whole row, so the pot's feet touch it.
    const int floorY = data->FloorY(height, g_BonsaiTransparent);
    int screenCols = width / cW;
    int screenRows = floorY / cH;
    if (screenCols < 24) screenCols = 24;
    if (screenRows < 15) screenRows = 15;
    const int baseY = g_BonsaiTransparent ? (std::max)(0, floorY - screenRows * cH) : 0;

    int cols = (std::min)(screenCols, g_BonsaiMaxWidth);
    int rows = (std::min)(screenRows, g_BonsaiMaxHeight);
    if (cols < 24) cols = 24;
    if (rows < 15) rows = 15;

    int offsetX = (screenCols - cols) / 2;
    int offsetY = screenRows - rows;

    bool isPrimary = data ? data->isPrimary : true;

    if (!s.initialized || s.widthInChars != cols || s.heightInChars != rows) {
        StartNewBonsai(s, cols, rows, isPrimary);
    }

    uint32_t now = NowMs32();
    float dt = (now - s.lastTick) / 1000.0f;
    if (dt <= 0.0f || dt > 0.1f) dt = 0.033f;
    s.lastTick = now;

    // Growth / Lifecycle State Machine
    if (s.state == 0) {
        // Growth phase: reveal cells sequentially from drawQueue
        if (!s.drawQueue.empty()) {
            int stepCount = (std::max)(2, (int)(s.drawQueue.size() / 140));
            for (int k = 0; k < stepCount && s.drawIndex < s.drawQueue.size(); ++k) {
                const auto& dc = s.drawQueue[s.drawIndex++];
                if (dc.x >= 0 && dc.x < cols && dc.y >= 0 && dc.y < rows) {
                    s.grid[dc.y * cols + dc.x].ch = dc.ch;
                    s.grid[dc.y * cols + dc.x].color = dc.color;
                }
            }
        }

        if (s.drawIndex >= s.drawQueue.size()) {
            s.state = 1; // Mature Serene Phase
            s.stateStartTime = now;
        }
    } else if (s.state == 1) {
        // Mature serene phase: foliage rustle & drifting petals
        uint32_t elapsed = now - s.stateStartTime;

        // Subtle foliage shimmer / breeze
        if (!s.leaves.empty() && (Rand() % 3 == 0)) {
            int flutterCount = 1 + (Rand() % 3);
            for (int k = 0; k < flutterCount; ++k) {
                const auto& pt = s.leaves[Rand() % s.leaves.size()];
                int idx = pt.y * cols + pt.x;
                char cur = s.grid[idx].ch;
                if (cur != ' ' && cur != '|' && cur != '/' && cur != '\\' && cur != '_') {
                    s.grid[idx].ch = LEAF_CHARS[Rand() % 4];
                }
            }
        }

        // Spawn falling petals from foliage clusters
        if (!s.leaves.empty() && (Rand() % 3 == 0)) {
            const auto& leaf = s.leaves[Rand() % s.leaves.size()];
            BonsaiPetal p;
            p.x = (float)leaf.x;
            p.y = (float)leaf.y;
            p.vx = 0.20f + (float)(Rand() % 25) / 100.0f;
            p.vy = 0.20f + (float)(Rand() % 20) / 100.0f;
            p.phase = (float)(Rand() % 628) / 100.0f;
            static const char PETAL_CHARS[] = { '*', '.', '~', '+' };
            p.ch = PETAL_CHARS[Rand() % 4];
            p.color = s.grid[leaf.y * cols + leaf.x].color;
            s.petals.push_back(p);
        }

        // Serene viewing duration: 18 seconds before renewal
        if (elapsed > 18000) {
            s.state = 2; // Renewal
            s.stateStartTime = now;
        }
    } else if (s.state == 2) {
        // Renewal: transition pause, then sprout a new tree
        uint32_t elapsed = now - s.stateStartTime;
        if (elapsed > 1500) {
            StartNewBonsai(s, cols, rows, isPrimary);
        }
    }

    // Update Petals
    for (size_t i = 0; i < s.petals.size(); ) {
        auto& p = s.petals[i];
        p.phase += dt * 2.0f;
        p.x += (p.vx + sinf(p.phase) * 0.4f) * (dt * 30.0f);
        p.y += p.vy * (dt * 30.0f);

        int screenX = offsetX + (int)p.x;
        int screenY = offsetY + (int)p.y;

        if (screenY >= screenRows || screenX < 0 || screenX >= screenCols) {
            s.petals.erase(s.petals.begin() + i);
        } else {
            ++i;
        }
    }

    // Render tree grid and drifting petals via GlyphAtlas
    if (s.atlasFont != data->termFont) {
        s.atlas.Build(data->termFont, L' ', 95);
        s.atlasFont = data->termFont;
    }

    auto toRgb = [](ColorRef c) -> uint32_t {
        return ((c & 0xFF) << 16) | (c & 0xFF00) | ((c >> 16) & 0xFF);
    };

    s.canvas.Begin(frame, 0, 0, width, height);

    for (int y = 0; y < rows; ++y) {
        const int py = (offsetY + y) * cH + baseY;
        for (int x = 0; x < cols; ++x) {
            const BonsaiCell& cell = s.grid[y * cols + x];
            if (cell.ch == ' ') continue;
            s.atlas.Draw(s.canvas, (offsetX + x) * cW, py, cell.ch - ' ', toRgb(cell.color));
        }
    }

    for (const auto& p : s.petals) {
        int screenX = offsetX + (int)p.x;
        int screenY = offsetY + (int)p.y;
        if (screenX >= 0 && screenX < screenCols && screenY >= 0 && screenY < screenRows && p.ch != ' ') {
            s.atlas.Draw(s.canvas, screenX * cW, screenY * cH + baseY, p.ch - ' ', toRgb(p.color));
        }
    }

}

REGISTER_SCREENSAVER(
    25,
    L"cbonsai (Bonsai Tree)",
    "cbonsai",
    { "cbonsai", "bonsai", "tree" },
    WRAP_FRAME(RenderBonsai),
    GetBonsaiSettings(),
    false,
    false,
    &g_BonsaiTransparent,
    OverlayKey::Outline
);

