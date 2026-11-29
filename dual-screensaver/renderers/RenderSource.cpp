#include "framework.h"
#include "ScreensaverRegistry.h"
#include "ScreenData.h"
#include "Settings.h"
#include "Resource.h"
#include "PixelCanvas.h"
#include "GlyphAtlas.h"
#include "ColorTheme.h"
#include "../settings/SourceSettings.h"
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <deque>
#include <random>
#include <string>
#include <vector>

namespace {

constexpr int SOURCE_ID = 40;
constexpr int GUTTER_COLS = 5;

// Renderer sources embedded as RCDATA, in resource-id order from IDR_SOURCE_0.
static const char* const SOURCE_NAMES[] = {
    "RenderASCIIQuarium.cpp", "RenderArkanoid.cpp", "RenderAsteroids.cpp", "RenderBadApple.cpp",
    "RenderBlank.cpp", "RenderBonsai.cpp", "RenderBriansBrain.cpp", "RenderClifford.cpp", "RenderClock.cpp",
    "RenderCurlNoise.cpp", "RenderDVD.cpp", "RenderDonut.cpp", "RenderDungeon.cpp", "RenderEarth.cpp",
    "RenderFire.cpp", "RenderGoL.cpp", "RenderGraphAlgorithms.cpp", "RenderGrid.cpp",
    "RenderHarmonograph.cpp", "RenderJulia.cpp", "RenderLangton.cpp", "RenderMandelbrot.cpp",
    "RenderMatrix.cpp", "RenderMaze.cpp", "RenderMazeLegacy.cpp", "RenderMemoryDump.cpp", "RenderMonitor.cpp",
    "RenderNyanCat.cpp", "RenderPacman.cpp", "RenderPendulum.cpp", "RenderPerlin.cpp", "RenderPipes.cpp",
    "RenderPong.cpp", "RenderPongLegacy.cpp", "RenderRandomSort.cpp", "RenderRandomSortLegacy.cpp",
    "RenderSand.cpp", "RenderSnake.cpp", "RenderSource.cpp", "RenderSpaceInvaders.cpp",
    "RenderSpaceInvadersLegacy.cpp", "RenderStars.cpp", "RenderTetris.cpp"
};
constexpr int SOURCE_COUNT = static_cast<int>(sizeof(SOURCE_NAMES) / sizeof(SOURCE_NAMES[0]));

struct Palette {
    uint32_t text, keyword, type, number, string, comment, preproc, gutter, header, cursor;
};

static Palette MakePalette() {
    Palette p = { 0xD4D4D4, 0x569CD6, 0x4EC9B0, 0xB5CEA8, 0xCE9178, 0x6A9955, 0xC586C0, 0x5A6478, 0x9CDCFE, 0xAEAFAD };
    if (g_SourceTheme != COLOR_THEME_DEFAULT) {
        const uint32_t base = GetColorThemeBase(g_SourceTheme, 0xFFFFFF);
        const uint32_t hi = GetColorThemeHighlight(g_SourceTheme, 0xFFFFFF);
        p.keyword = base;
        p.type = ScaleRgb(base, 200);
        p.preproc = ScaleRgb(base, 230);
        p.number = hi;
        p.string = ScaleRgb(hi, 210);
        p.comment = ScaleRgb(base, 110);
        p.header = hi;
        p.cursor = base;
    }
    if (!g_SourceColors) {
        p.keyword = p.type = p.number = p.string = p.comment = p.preproc = p.text;
    }
    return p;
}

static bool IsKeyword(const std::string& w) {
    static const char* const KW[] = {
        "auto", "break", "case", "const", "constexpr", "continue", "default", "delete", "do", "else", "enum",
        "for", "if", "inline", "namespace", "new", "nullptr", "return", "sizeof", "static", "static_cast",
        "reinterpret_cast", "struct", "switch", "template", "this", "true", "false", "typedef", "using", "while", "class"
    };
    for (const char* k : KW) if (w == k) return true;
    return false;
}

static bool IsType(const std::string& w) {
    static const char* const TY[] = {
        "void", "bool", "char", "int", "float", "double", "long", "short", "unsigned", "size_t", "uint8_t",
        "uint16_t", "uint32_t", "uint64_t", "int64_t", "HDC", "RECT", "DWORD", "ULONGLONG", "std", "vector", "string"
    };
    for (const char* t : TY) if (w == t) return true;
    return false;
}

// Colors one line. `inComment` carries an open /* */ block from line to line.
static void ColorLine(const std::string& s, bool& inComment, const Palette& p, std::vector<uint32_t>& out) {
    out.assign(s.size(), p.text);
    size_t i = 0;
    size_t first = s.find_first_not_of(' ');
    if (!inComment && first != std::string::npos && s[first] == '#') {
        std::fill(out.begin() + first, out.end(), p.preproc);
        return;
    }
    while (i < s.size()) {
        if (inComment) {
            const size_t end = s.find("*/", i);
            const size_t stop = end == std::string::npos ? s.size() : end + 2;
            std::fill(out.begin() + i, out.begin() + stop, p.comment);
            if (end != std::string::npos) inComment = false;
            i = stop;
            continue;
        }
        const char c = s[i];
        if (c == '/' && i + 1 < s.size() && s[i + 1] == '/') {
            std::fill(out.begin() + i, out.end(), p.comment);
            return;
        }
        if (c == '/' && i + 1 < s.size() && s[i + 1] == '*') {
            inComment = true;
            continue;
        }
        if (c == '"' || c == '\'') {
            size_t j = i + 1;
            while (j < s.size() && s[j] != c) j += (s[j] == '\\') ? 2 : 1;
            const size_t stop = (std::min)(s.size(), j + 1);
            std::fill(out.begin() + i, out.begin() + stop, p.string);
            i = stop;
            continue;
        }
        if (isdigit(static_cast<unsigned char>(c))) {
            size_t j = i;
            while (j < s.size() && (isalnum(static_cast<unsigned char>(s[j])) || s[j] == '.')) ++j;
            std::fill(out.begin() + i, out.begin() + j, p.number);
            i = j;
            continue;
        }
        if (isalpha(static_cast<unsigned char>(c)) || c == '_') {
            size_t j = i;
            while (j < s.size() && (isalnum(static_cast<unsigned char>(s[j])) || s[j] == '_')) ++j;
            const std::string word = s.substr(i, j - i);
            const uint32_t col = IsKeyword(word) ? p.keyword : (IsType(word) ? p.type : p.text);
            std::fill(out.begin() + i, out.begin() + j, col);
            i = j;
            continue;
        }
        ++i;
    }
}

// Embedded file as plain printable ASCII: no CRs, tabs as four spaces, anything else as '?'.
static std::string LoadSource(int index) {
    HMODULE mod = GetModuleHandle(NULL);
    HRSRC res = FindResource(mod, MAKEINTRESOURCE(IDR_SOURCE_0 + index), RT_RCDATA);
    if (!res) return {};
    HGLOBAL mem = LoadResource(mod, res);
    const char* bytes = mem ? static_cast<const char*>(LockResource(mem)) : nullptr;
    const DWORD size = SizeofResource(mod, res);
    if (!bytes || size == 0) return {};

    std::string out;
    out.reserve(size);
    for (DWORD i = 0; i < size; ++i) {
        const unsigned char c = static_cast<unsigned char>(bytes[i]);
        if (c == '\r') continue;
        if (c == '\t') out += "    ";
        else if (c == '\n' || (c >= 32 && c < 127)) out += static_cast<char>(c);
        else if (c >= 0xC0) out += '?';  // first byte of a UTF-8 sequence; continuation bytes are dropped
    }
    return out;
}

// Differs per launch and per monitor, unlike the shared time-seeded rand().
static uint32_t NewSeed() {
    LARGE_INTEGER qpc;
    QueryPerformanceCounter(&qpc);
    static std::atomic<uint32_t> counter{ 0 };
    std::seed_seq seq{ static_cast<uint32_t>(qpc.QuadPart), static_cast<uint32_t>(qpc.QuadPart >> 32),
                       static_cast<uint32_t>(GetCurrentProcessId()), counter.fetch_add(1) };
    uint32_t seed = 0;
    seq.generate(&seed, &seed + 1);
    return seed;
}

struct SourceLine {
    std::string text;
    bool startsInComment = false;
    int number = 1;
};

struct SourceState {
    std::mt19937 rng{ NewSeed() };
    std::vector<int> playlist;  // shuffled file indices, consumed from the back
    std::string file;
    int fileIndex = -1;
    size_t pos = 0;
    std::deque<SourceLine> lines;

    double charAccum = 0.0;
    double pauseLeft = 0.0;
    double typoLeft = 0.0;
    bool typoPending = false;
    ULONGLONG lastTick = 0;

    GlyphAtlas atlas;
    int fontPx = 0;
    int charW = 8;
    int charH = 16;
    int cols = 0;
    int rows = 0;
    PixelCanvas canvas;
    bool needFull = true;
    bool lineChanged = true;
    bool cursorOn = true;
    std::vector<uint32_t> colors;
};

static int CodeRows(const SourceState& s) {
    return (std::max)(1, s.rows - 1);
}

// Every file plays once per shuffled round; a new round never opens with the file just shown.
static void StartFile(SourceState& s) {
    if (s.playlist.empty()) {
        for (int i = 0; i < SOURCE_COUNT; ++i) s.playlist.push_back(i);
        std::shuffle(s.playlist.begin(), s.playlist.end(), s.rng);
        if (SOURCE_COUNT > 1 && s.playlist.back() == s.fileIndex) std::swap(s.playlist.front(), s.playlist.back());
    }
    const int next = s.playlist.back();
    s.playlist.pop_back();
    s.fileIndex = next;
    s.file = LoadSource(next);
    s.pos = 0;
    s.lines.clear();
    s.lines.push_back(SourceLine{});
    s.needFull = true;
}

static void NewLine(SourceState& s, const Palette& pal) {
    bool inComment = s.lines.back().startsInComment;
    ColorLine(s.lines.back().text, inComment, pal, s.colors);
    SourceLine line;
    line.startsInComment = inComment;
    line.number = s.lines.back().number + 1;
    s.lines.push_back(line);
    while (static_cast<int>(s.lines.size()) > CodeRows(s)) {
        s.lines.pop_front();
    }
    s.needFull = true;
}

static void Type(SourceState& s, double dt, const Palette& pal) {
    if (s.pauseLeft > 0.0) {
        s.pauseLeft -= dt;
        if (s.pauseLeft <= 0.0) StartFile(s);
        return;
    }
    if (s.typoPending) {
        s.typoLeft -= dt;
        if (s.typoLeft <= 0.0) {
            if (!s.lines.back().text.empty()) s.lines.back().text.pop_back();
            s.typoPending = false;
            s.lineChanged = true;
        }
        return;
    }

    s.charAccum += dt * std::clamp(g_SourceSpeed, 20, 400);
    while (s.charAccum >= 1.0) {
        s.charAccum -= 1.0;
        if (s.pos >= s.file.size()) {
            s.pauseLeft = (std::max)(0.05, static_cast<double>(g_SourcePause));
            s.charAccum = 0.0;
            return;
        }
        const char c = s.file[s.pos];
        if (isalpha(static_cast<unsigned char>(c)) && static_cast<int>(s.rng() % 100) < std::clamp(g_SourceTypo, 0, 10)) {
            s.lines.back().text += static_cast<char>('a' + s.rng() % 26);
            s.typoPending = true;
            s.typoLeft = 0.15 + (s.rng() % 100) * 0.002;
            s.lineChanged = true;
            s.charAccum = 0.0;
            return;
        }
        ++s.pos;
        if (c == '\n') {
            NewLine(s, pal);
            // Editors auto-indent: the leading spaces of the next line appear at once.
            while (s.pos < s.file.size() && s.file[s.pos] == ' ') {
                s.lines.back().text += ' ';
                ++s.pos;
            }
        } else {
            s.lines.back().text += c;
        }
        s.lineChanged = true;
    }
}

static void DrawChars(SourceState& s, int col, int row, const char* text, size_t len, uint32_t rgb) {
    for (size_t i = 0; i < len && col + static_cast<int>(i) < s.cols; ++i) {
        const char c = text[i];
        if (c > ' ' && c < 127) s.atlas.Draw(s.canvas, (col + static_cast<int>(i)) * s.charW, row * s.charH, c - ' ', rgb);
    }
}

static void DrawLine(SourceState& s, int row, const SourceLine& line, bool current, const Palette& pal) {
    int col = 0;
    if (g_SourceLineNumbers) {
        char num[16];
        const int n = sprintf_s(num, "%4d", line.number);
        DrawChars(s, 0, row, num, static_cast<size_t>(n), current ? pal.header : pal.gutter);
        col = GUTTER_COLS;
    }
    bool inComment = line.startsInComment;
    ColorLine(line.text, inComment, pal, s.colors);
    for (size_t i = 0; i < line.text.size() && col + static_cast<int>(i) < s.cols; ++i) {
        const char c = line.text[i];
        if (c > ' ' && c < 127) s.atlas.Draw(s.canvas, (col + static_cast<int>(i)) * s.charW, row * s.charH, c - ' ', s.colors[i]);
    }
    if (current && s.cursorOn) {
        const int cx = col + static_cast<int>(line.text.size());
        if (cx < s.cols) s.canvas.FillRect(cx * s.charW, row * s.charH + 1, (std::max)(2, s.charW), s.charH - 2, pal.cursor);
    }
}

} // namespace

void RenderSource(HDC memDC, ScreenData* data, int width, int height, const RECT& rect) {
    if (width <= 0 || height <= 0) return;
    auto& s = data->GetCustomState<SourceState>(SOURCE_ID);

    const int fontPx = data->isPreview ? 9 : (std::max)(10, g_TextSize - 2);
    if (s.fontPx != fontPx) {
        HFONT font = CreateFontA(fontPx, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
            OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, FIXED_PITCH | FF_MODERN, "Consolas");
        HGDIOBJ old = SelectObject(memDC, font);
        TEXTMETRICA tm = {};
        GetTextMetricsA(memDC, &tm);
        SelectObject(memDC, old);
        s.charW = (std::max)(4, static_cast<int>(tm.tmAveCharWidth));
        s.charH = (std::max)(8, static_cast<int>(tm.tmHeight));
        s.atlas.Build(memDC, font, L' ', 95);
        DeleteObject(font);
        s.fontPx = fontPx;
        s.needFull = true;
    }

    const int cols = (std::max)(1, width / s.charW);
    const int rows = (std::max)(2, height / s.charH);
    if (cols != s.cols || rows != s.rows) {
        s.cols = cols;
        s.rows = rows;
        while (static_cast<int>(s.lines.size()) > CodeRows(s)) s.lines.pop_front();
        s.needFull = true;
    }
    if (s.fileIndex < 0) {
        StartFile(s);
        s.lastTick = GetTickCount64();
    }

    const Palette pal = MakePalette();
    const ULONGLONG now = GetTickCount64();
    const double dt = std::clamp(static_cast<double>(now - s.lastTick) / 1000.0, 0.0, 0.2);
    s.lastTick = now;
    Type(s, dt, pal);

    const bool cursorOn = ((now / 530) & 1) == 0;
    if (cursorOn != s.cursorOn) {
        s.cursorOn = cursorOn;
        s.lineChanged = true;
    }

    s.canvas.Begin(memDC, rect.left, rect.top, width, height);
    const bool full = s.needFull || data->fullRedraw || !s.canvas.IsDirect();
    const int currentRow = static_cast<int>(s.lines.size());  // row 0 is the tab bar

    if (full) {
        s.canvas.Clear(0x000000);
        s.canvas.FillRect(0, 0, width, s.charH, 0x1E1E28);
        if (s.fileIndex >= 0) {
            char tab[64];
            const int n = sprintf_s(tab, " * %s ", SOURCE_NAMES[s.fileIndex]);
            s.canvas.FillRect(0, 0, n * s.charW, s.charH, 0x2D2D3C);
            s.canvas.FillRect(0, s.charH - 2, n * s.charW, 2, pal.keyword);
            DrawChars(s, 0, 0, tab, static_cast<size_t>(n), pal.header);
        }
        for (size_t i = 0; i < s.lines.size(); ++i) {
            DrawLine(s, static_cast<int>(i) + 1, s.lines[i], i + 1 == s.lines.size(), pal);
        }
    } else if (s.lineChanged) {
        data->MarkClean();
        const int y = currentRow * s.charH;
        s.canvas.FillRect(0, y, width, s.charH, 0x000000);
        DrawLine(s, currentRow, s.lines.back(), true, pal);
        data->MarkDirty(RECT{ rect.left, rect.top + y, rect.left + width, rect.top + y + s.charH });
    } else {
        data->MarkClean();
    }
    s.canvas.End(memDC);

    s.needFull = false;
    s.lineChanged = false;
}

REGISTER_SCREENSAVER(
    SOURCE_ID,
    L"Scrolling Source Code",
    "source",
    { "source", "code" },
    WRAP_LEGACY(RenderSource),
    GetSourceSettings(),
    true
);
