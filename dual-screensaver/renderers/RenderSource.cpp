#include "ScreensaverRegistry.h"
#include "ScreenData.h"
#include "../settings/ClockSettings.h"
#include "Assets.h"
#include "PixelCanvas.h"
#include "GlyphAtlas.h"
#include "ColorTheme.h"
#include "../settings/SourceSettings.h"
#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <deque>
#include <random>
#include <string>
#include <vector>
#include "Random.h"
#include "Clock.h"

namespace {

constexpr int SOURCE_ID = 40;
constexpr int GUTTER_COLS = 6;
constexpr int MINIMAP_BUCKETS = 44;

// Renderer sources built into the executable, in the order RendererSourceAsset numbers them.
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
    "RenderSpaceInvadersLegacy.cpp", "RenderStars.cpp", "RenderTetris.cpp", "RenderGlitch.cpp",
    "RenderPcbRouter.cpp", "RenderWindowWalkers.cpp", "RenderPopupShells.cpp", "RenderMelt.cpp",
    "RenderSnow.cpp", "RenderFifteen.cpp"
};
constexpr int SOURCE_COUNT = static_cast<int>(sizeof(SOURCE_NAMES) / sizeof(SOURCE_NAMES[0]));

enum TokenKind : uint8_t {
    TokNone = 0,
    TokText,
    TokControl,
    TokStorage,
    TokType,
    TokFunc,
    TokConstant,
    TokNumber,
    TokString,
    TokEscape,
    TokComment,
    TokPreproc,
    TokPunct,
    TokBracket0,
    TokBracket1,
    TokBracket2,
    TokCount
};

struct Palette {
    uint32_t tokens[TokCount];
    uint32_t bg;
    uint32_t activeLine;
    uint32_t tabBarBg;
    uint32_t tabActiveBg;
    uint32_t tabInactiveBg;
    uint32_t tabInactiveFg;
    uint32_t tabAccent;
    uint32_t statusBg;
    uint32_t statusAccent;
    uint32_t statusOk;
    uint32_t statusText;
    uint32_t gutter;
    uint32_t gutterActive;
    uint32_t gutterSep;
    uint32_t gitAdd;
    uint32_t indentGuide;
    uint32_t header;
    uint32_t cursor;
    uint32_t ghost;
    uint32_t matchBg;
    uint32_t popupBg;
    uint32_t popupBorder;
    uint32_t popupSel;
    uint32_t minimapBg;
    uint32_t minimapView;
};

static uint32_t BlendRgb(uint32_t a, uint32_t b, int t255) {
    const int inv = 255 - t255;
    const uint32_t r = (((a >> 16) & 0xFF) * inv + ((b >> 16) & 0xFF) * t255) / 255;
    const uint32_t g = (((a >> 8) & 0xFF) * inv + ((b >> 8) & 0xFF) * t255) / 255;
    const uint32_t bl = ((a & 0xFF) * inv + (b & 0xFF) * t255) / 255;
    return (r << 16) | (g << 8) | bl;
}

static Palette MakePalette() {
    Palette p = {};
    p.tokens[TokNone]     = 0x0B0D13;
    p.tokens[TokText]     = 0xD4D8E2;
    p.tokens[TokControl]  = 0xC586C0;
    p.tokens[TokStorage]  = 0x569CD6;
    p.tokens[TokType]     = 0x4EC9B0;
    p.tokens[TokFunc]     = 0xDCDCAA;
    p.tokens[TokConstant] = 0x4FC1FF;
    p.tokens[TokNumber]   = 0xB5CEA8;
    p.tokens[TokString]   = 0xCE9178;
    p.tokens[TokEscape]   = 0xD7BA7D;
    p.tokens[TokComment]  = 0x6A9955;
    p.tokens[TokPreproc]  = 0xC586C0;
    p.tokens[TokPunct]    = 0x8E97A8;
    p.tokens[TokBracket0] = 0xE5C07B;
    p.tokens[TokBracket1] = 0xDA70D6;
    p.tokens[TokBracket2] = 0x56B6C2;

    p.bg            = 0x0B0D13;
    p.activeLine    = 0x151924;
    p.tabBarBg      = 0x12151E;
    p.tabActiveBg   = 0x1D2230;
    p.tabInactiveBg = 0x161924;
    p.tabInactiveFg = 0x7A8396;
    p.tabAccent     = 0x569CD6;
    p.statusBg      = 0x141824;
    p.statusAccent  = 0x264F78;
    p.statusOk      = 0x2E7D4F;
    p.statusText    = 0xC8D0E0;
    p.gutter        = 0x4D5566;
    p.gutterActive  = 0xC8D4E8;
    p.gutterSep     = 0x1D2230;
    p.gitAdd        = 0x3FB950;
    p.indentGuide   = 0x1D2230;
    p.header        = 0x9CDCFE;
    p.cursor        = 0xAEAFAD;
    p.ghost         = 0x485064;
    p.matchBg       = 0x2A364F;
    p.popupBg       = 0x171B26;
    p.popupBorder   = 0x36405A;
    p.popupSel      = 0x263A59;
    p.minimapBg     = 0x0E1118;
    p.minimapView   = 0x1B2130;

    if (g_SourceTheme != COLOR_THEME_DEFAULT) {
        const uint32_t base = GetColorThemeBase(g_SourceTheme, 0xFFFFFF);
        const uint32_t hi = GetColorThemeHighlight(g_SourceTheme, 0xFFFFFF);
        p.tokens[TokControl]  = base;
        p.tokens[TokStorage]  = ScaleRgb(base, 220);
        p.tokens[TokType]     = ScaleRgb(base, 195);
        p.tokens[TokFunc]     = hi;
        p.tokens[TokConstant] = BlendRgb(base, hi, 140);
        p.tokens[TokPreproc]  = ScaleRgb(base, 235);
        p.tokens[TokNumber]   = hi;
        p.tokens[TokString]   = ScaleRgb(hi, 210);
        p.tokens[TokEscape]   = hi;
        p.tokens[TokComment]  = ScaleRgb(base, 110);
        p.tokens[TokPunct]    = ScaleRgb(base, 165);
        p.tokens[TokBracket0] = hi;
        p.tokens[TokBracket1] = base;
        p.tokens[TokBracket2] = ScaleRgb(hi, 180);

        p.bg            = BlendRgb(0x06070A, base, 10);
        p.activeLine    = BlendRgb(0x101218, base, 26);
        p.tabBarBg      = BlendRgb(0x0B0C10, base, 18);
        p.tabActiveBg   = BlendRgb(0x141720, base, 34);
        p.tabInactiveBg = BlendRgb(0x0E1016, base, 20);
        p.tabAccent     = base;
        p.statusBg      = BlendRgb(0x0C0E14, base, 22);
        p.statusAccent  = ScaleRgb(base, 95);
        p.statusOk      = ScaleRgb(hi, 110);
        p.gutter        = ScaleRgb(base, 95);
        p.gutterActive  = hi;
        p.gutterSep     = ScaleRgb(base, 45);
        p.gitAdd        = base;
        p.indentGuide   = ScaleRgb(base, 40);
        p.header        = hi;
        p.cursor        = base;
        p.ghost         = ScaleRgb(base, 85);
        p.matchBg       = ScaleRgb(base, 70);
        p.popupBg       = BlendRgb(0x0E1016, base, 26);
        p.popupBorder   = ScaleRgb(base, 120);
        p.popupSel      = ScaleRgb(base, 85);
        p.minimapBg     = BlendRgb(0x08090D, base, 14);
        p.minimapView   = BlendRgb(0x12151E, base, 34);
    }

    if (!g_SourceColors) {
        p.bg = 0x000000;
        p.activeLine = 0x101014;
        p.minimapBg = 0x060608;
        p.minimapView = 0x18181E;
        for (int i = TokText; i < TokCount; ++i) p.tokens[i] = p.tokens[TokText];
        p.tokens[TokComment] = 0x808080;
        p.gitAdd = 0x707070;
    }
    return p;
}

static bool IsControlKeyword(const std::string& w) {
    static const char* const KW[] = {
        "break", "case", "catch", "continue", "default", "do", "else", "for",
        "goto", "if", "return", "switch", "throw", "try", "while"
    };
    for (const char* k : KW) if (w == k) return true;
    return false;
}

static bool IsStorageKeyword(const std::string& w) {
    static const char* const KW[] = {
        "auto", "class", "const", "const_cast", "constexpr", "delete", "enum", "explicit",
        "false", "inline", "mutable", "namespace", "new", "noexcept", "nullptr", "operator",
        "override", "private", "protected", "public", "reinterpret_cast", "sizeof", "static",
        "static_cast", "struct", "template", "this", "true", "typedef", "typename", "using", "virtual"
    };
    for (const char* k : KW) if (w == k) return true;
    return false;
}

static bool IsBuiltinType(const std::string& w) {
    static const char* const TY[] = {
        "void", "bool", "char", "wchar_t", "int", "float", "double", "long", "short",
        "unsigned", "signed", "size_t", "ptrdiff_t", "uint8_t", "uint16_t", "uint32_t",
        "uint64_t", "int8_t", "int16_t", "int32_t", "int64_t", "HDC", "RECT", "HWND",
        "std", "vector", "string", "deque", "array", "pair", "map", "set", "mt19937"
    };
    for (const char* t : TY) if (w == t) return true;
    return false;
}

static bool IsAllCapsConst(const std::string& w) {
    if (w.size() < 2) return false;
    bool hasUpper = false;
    for (const char ch : w) {
        const unsigned char u = static_cast<unsigned char>(ch);
        if (std::islower(u)) return false;
        if (std::isupper(u)) hasUpper = true;
    }
    return hasUpper;
}

static bool IsPascalType(const std::string& w) {
    if (w.size() < 2) return false;
    if (!std::isupper(static_cast<unsigned char>(w[0]))) return false;
    for (size_t i = 1; i < w.size(); ++i) {
        if (std::islower(static_cast<unsigned char>(w[i]))) return true;
    }
    return false;
}

// Classifies every character of one line into a TokenKind. `inComment` carries an open /* */ block.
static void TokenizeLine(const std::string& s, bool& inComment, std::vector<uint8_t>& out) {
    out.assign(s.size(), TokText);
    size_t i = 0;
    const size_t first = s.find_first_not_of(' ');
    if (!inComment && first != std::string::npos && s[first] == '#') {
        size_t j = first + 1;
        while (j < s.size() && (std::isalpha(static_cast<unsigned char>(s[j])) || s[j] == '_')) ++j;
        std::fill(out.begin() + static_cast<ptrdiff_t>(first), out.begin() + static_cast<ptrdiff_t>(j), TokPreproc);
        i = j;
        // Highlight <header> or "header" after #include.
        if (s.compare(first, j - first, "#include") == 0) {
            while (i < s.size() && s[i] == ' ') ++i;
            if (i < s.size() && (s[i] == '<' || s[i] == '"')) {
                const char close = s[i] == '<' ? '>' : '"';
                size_t k = i + 1;
                while (k < s.size() && s[k] != close) ++k;
                const size_t stop = (std::min)(s.size(), k + 1);
                std::fill(out.begin() + static_cast<ptrdiff_t>(i), out.begin() + static_cast<ptrdiff_t>(stop), TokString);
                i = stop;
            }
        }
    }

    int bracketDepth = 0;
    while (i < s.size()) {
        if (inComment) {
            const size_t end = s.find("*/", i);
            const size_t stop = end == std::string::npos ? s.size() : end + 2;
            std::fill(out.begin() + static_cast<ptrdiff_t>(i), out.begin() + static_cast<ptrdiff_t>(stop), TokComment);
            if (end != std::string::npos) inComment = false;
            i = stop;
            continue;
        }
        const char c = s[i];
        if (c == '/' && i + 1 < s.size() && s[i + 1] == '/') {
            std::fill(out.begin() + static_cast<ptrdiff_t>(i), out.end(), TokComment);
            return;
        }
        if (c == '/' && i + 1 < s.size() && s[i + 1] == '*') {
            out[i] = TokComment;
            out[i + 1] = TokComment;
            inComment = true;
            i += 2;
            continue;
        }
        if (c == '"' || c == '\'') {
            out[i] = TokString;
            size_t j = i + 1;
            while (j < s.size() && s[j] != c) {
                if (s[j] == '\\' && j + 1 < s.size()) {
                    out[j] = TokEscape;
                    out[j + 1] = TokEscape;
                    j += 2;
                } else {
                    out[j] = TokString;
                    ++j;
                }
            }
            if (j < s.size()) {
                out[j] = TokString;
                ++j;
            }
            i = j;
            continue;
        }
        if (std::isdigit(static_cast<unsigned char>(c))) {
            size_t j = i;
            while (j < s.size() && (std::isalnum(static_cast<unsigned char>(s[j])) || s[j] == '.' || s[j] == '\'')) ++j;
            std::fill(out.begin() + static_cast<ptrdiff_t>(i), out.begin() + static_cast<ptrdiff_t>(j), TokNumber);
            i = j;
            continue;
        }
        if (std::isalpha(static_cast<unsigned char>(c)) || c == '_') {
            size_t j = i;
            while (j < s.size() && (std::isalnum(static_cast<unsigned char>(s[j])) || s[j] == '_')) ++j;
            const std::string word = s.substr(i, j - i);
            size_t peek = j;
            while (peek < s.size() && s[peek] == ' ') ++peek;
            const bool isCall = peek < s.size() && s[peek] == '(';
            const bool isScope = j + 1 < s.size() && s[j] == ':' && s[j + 1] == ':';

            uint8_t tok = TokText;
            if (IsControlKeyword(word)) tok = TokControl;
            else if (IsStorageKeyword(word)) tok = TokStorage;
            else if (IsBuiltinType(word) || isScope) tok = TokType;
            else if (isCall) tok = TokFunc;
            else if (IsAllCapsConst(word) || (word.size() > 2 && word[0] == 'g' && word[1] == '_')) tok = TokConstant;
            else if (IsPascalType(word)) tok = TokType;

            std::fill(out.begin() + static_cast<ptrdiff_t>(i), out.begin() + static_cast<ptrdiff_t>(j), tok);
            i = j;
            continue;
        }
        if (c == '(' || c == '{' || c == '[') {
            out[i] = static_cast<uint8_t>(TokBracket0 + (bracketDepth % 3));
            ++bracketDepth;
            ++i;
            continue;
        }
        if (c == ')' || c == '}' || c == ']') {
            if (bracketDepth > 0) --bracketDepth;
            out[i] = static_cast<uint8_t>(TokBracket0 + (bracketDepth % 3));
            ++i;
            continue;
        }
        if (c != ' ') out[i] = TokPunct;
        ++i;
    }
}

static char NearbyKey(char c, std::mt19937& rng) {
    static const char* const ROWS[3] = { "qwertyuiop", "asdfghjkl", "zxcvbnm" };
    const bool upper = std::isupper(static_cast<unsigned char>(c)) != 0;
    const char lo = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    for (int r = 0; r < 3; ++r) {
        for (int i = 0; ROWS[r][i] != '\0'; ++i) {
            if (ROWS[r][i] != lo) continue;
            char cand[4];
            int n = 0;
            if (i > 0) cand[n++] = ROWS[r][i - 1];
            if (ROWS[r][i + 1] != '\0') cand[n++] = ROWS[r][i + 1];
            if (r > 0 && i < 9 && ROWS[r - 1][i] != '\0') cand[n++] = ROWS[r - 1][i];
            if (r < 2 && i < 7 && ROWS[r + 1][i] != '\0') cand[n++] = ROWS[r + 1][i];
            if (n > 0) {
                const char pick = cand[rng() % static_cast<size_t>(n)];
                return upper ? static_cast<char>(std::toupper(static_cast<unsigned char>(pick))) : pick;
            }
        }
    }
    return static_cast<char>((upper ? 'A' : 'a') + (rng() % 26));
}

// Embedded file as plain printable ASCII: no CRs, tabs as four spaces, anything else as '?'.
static std::string LoadSource(int index) {
    const AssetView asset = RendererSourceAsset(index);
    const char* bytes = reinterpret_cast<const char*>(asset.data);
    const size_t size = asset.size;
    if (!bytes || size == 0) return {};

    std::string out;
    out.reserve(size);
    for (size_t i = 0; i < size; ++i) {
        const unsigned char c = static_cast<unsigned char>(bytes[i]);
        if (c == '\r') continue;
        if (c == '\t') out += "    ";
        else if (c == '\n' || (c >= 32 && c < 127)) out += static_cast<char>(c);
        else if (c >= 0xC0) out += '?';
    }
    return out;
}

struct SourceLine {
    std::string text;
    bool startsInComment = false;
    int number = 1;
    bool modified = true;
};

struct MinimapRow {
    std::array<uint8_t, MINIMAP_BUCKETS> buckets{};
};

struct PopupState {
    bool active = false;
    int anchorCol = 0;
    int prefixLen = 0;
    std::vector<std::string> items;
    std::vector<uint8_t> kinds; // 0 = var, 1 = fn, 2 = type
    int selected = 0;
    int targetIdx = 0;
    size_t wordEndPos = 0;
    double timer = 0.0;
};

struct SourceState {
    std::mt19937 rng{ RandSeed() };
    std::vector<int> playlist;
    std::deque<int> recentTabs;
    std::string file;
    int fileIndex = -1;
    int totalFileLines = 1;
    size_t pos = 0;
    std::deque<SourceLine> lines;
    std::vector<MinimapRow> minimap;
    std::vector<std::string> fileSymbols;

    double charAccum = 0.0;
    double pauseLeft = 0.0;
    double pauseTotal = 1.0;
    double thinkLeft = 0.0;
    double typoTimer = 0.0;
    int typoBackspaces = 0;
    bool fileSaved = false;
    int lastSpinnerStep = -1;

    PopupState popup;
    int popupCooldown = 3;
    bool ghostActive = false;
    double ghostWait = 0.0;
    size_t ghostTargetPos = 0;
    int ghostCooldown = 4;

    uint64_t lastTick = 0;
    GlyphAtlas atlas;
    int fontPx = 0;
    int charW = 8;
    int charH = 16;
    int cols = 0;
    int rows = 0;
    PixelCanvas canvas;
    bool needFull = true;
    bool lineChanged = true;
    bool statusOnlyDirty = false;
    bool cursorOn = true;
    int lastTheme = -1;
    bool lastColors = true;
    bool lastLineNumbers = true;
    std::vector<uint8_t> tokens;
};

static bool HasStatusBar(const SourceState& s) {
    return s.rows >= 4;
}

static int CodeRows(const SourceState& s) {
    return (std::max)(1, s.rows - (HasStatusBar(s) ? 2 : 1));
}

static int MinimapWidth(const SourceState& s, const ScreenData* data, int width) {
    if (data->isPreview || s.cols < 56 || width < 480) return 0;
    return std::clamp(width / 11, 76, 128);
}

static void AnalyzeFile(SourceState& s) {
    s.minimap.clear();
    s.fileSymbols.clear();
    s.totalFileLines = 1;

    std::vector<uint8_t> tok;
    std::vector<std::string> syms;
    bool inComment = false;
    size_t lineStart = 0;
    while (lineStart <= s.file.size()) {
        size_t lineEnd = s.file.find('\n', lineStart);
        if (lineEnd == std::string::npos) lineEnd = s.file.size();
        const std::string line = s.file.substr(lineStart, lineEnd - lineStart);
        TokenizeLine(line, inComment, tok);

        MinimapRow mr;
        for (size_t i = 0; i < line.size() && i < MINIMAP_BUCKETS * 2; ++i) {
            if (line[i] <= ' ') continue;
            const int b = static_cast<int>(i / 2);
            if (mr.buckets[b] == TokNone || mr.buckets[b] == TokPunct) mr.buckets[b] = tok[i];
        }
        s.minimap.push_back(mr);

        // Collect real identifiers for IntelliSense suggestions.
        if (syms.size() < 600) {
            for (size_t i = 0; i < line.size();) {
                if (tok[i] == TokComment || tok[i] == TokString || tok[i] == TokEscape) {
                    ++i;
                    continue;
                }
                if (std::isalpha(static_cast<unsigned char>(line[i])) || line[i] == '_') {
                    size_t j = i;
                    while (j < line.size() && (std::isalnum(static_cast<unsigned char>(line[j])) || line[j] == '_')) ++j;
                    if (j - i >= 6 && j - i <= 26) syms.push_back(line.substr(i, j - i));
                    i = j;
                } else {
                    ++i;
                }
            }
        }

        if (lineEnd >= s.file.size()) break;
        lineStart = lineEnd + 1;
    }

    s.totalFileLines = (std::max)(1, static_cast<int>(s.minimap.size()));
    std::sort(syms.begin(), syms.end());
    syms.erase(std::unique(syms.begin(), syms.end()), syms.end());
    s.fileSymbols = std::move(syms);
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
    s.fileSaved = false;
    s.lastSpinnerStep = -1;
    s.typoBackspaces = 0;
    s.thinkLeft = 0.0;
    s.popup.active = false;
    s.popupCooldown = 3;
    s.ghostActive = false;
    s.ghostCooldown = 4;

    auto it = std::find(s.recentTabs.begin(), s.recentTabs.end(), next);
    if (it != s.recentTabs.end()) s.recentTabs.erase(it);
    s.recentTabs.push_back(next);
    while (s.recentTabs.size() > 4) s.recentTabs.pop_front();

    AnalyzeFile(s);
    s.needFull = true;
}

static void NewLine(SourceState& s) {
    bool inComment = s.lines.back().startsInComment;
    TokenizeLine(s.lines.back().text, inComment, s.tokens);
    SourceLine line;
    line.startsInComment = inComment;
    line.number = s.lines.back().number + 1;
    s.lines.push_back(line);
    while (static_cast<int>(s.lines.size()) > CodeRows(s)) {
        s.lines.pop_front();
    }
    if (s.popupCooldown > 0) --s.popupCooldown;
    if (s.ghostCooldown > 0) --s.ghostCooldown;
    s.ghostActive = false;
    s.needFull = true;
}

static uint8_t SymbolKind(const std::string& w) {
    if (IsBuiltinType(w) || IsPascalType(w)) return 2;
    if (w.size() > 2 && w[0] == 'g' && w[1] == '_') return 0;
    if (w.find("Render") == 0 || w.find("Draw") == 0 || w.find("Get") == 0 || w.find("Make") == 0 || w.find("Is") == 0) return 1;
    return 0;
}

static bool TryStartPopup(SourceState& s) {
    if (s.popup.active || s.ghostActive || s.popupCooldown > 0 || s.rows < 10) return false;
    const std::string& line = s.lines.back().text;
    if (line.empty()) return false;

    // Must be mid-identifier, not inside comment or string.
    bool inComment = s.lines.back().startsInComment;
    TokenizeLine(line, inComment, s.tokens);
    const uint8_t lastTok = s.tokens.back();
    if (lastTok == TokComment || lastTok == TokString || lastTok == TokEscape || lastTok == TokNumber) return false;

    size_t start = line.size();
    while (start > 0 && (std::isalnum(static_cast<unsigned char>(line[start - 1])) || line[start - 1] == '_')) --start;
    const int prefixLen = static_cast<int>(line.size() - start);
    if (prefixLen < 3 || prefixLen > 5) return false;

    size_t endPos = s.pos;
    while (endPos < s.file.size() && (std::isalnum(static_cast<unsigned char>(s.file[endPos])) || s.file[endPos] == '_')) ++endPos;
    const size_t tailLen = endPos - s.pos;
    if (tailLen < 4 || tailLen > 24) return false;

    const std::string prefix = line.substr(start);
    const std::string fullWord = prefix + s.file.substr(s.pos, tailLen);
    if ((s.rng() % 100) >= 18) return false;

    std::vector<std::string> cands;
    cands.push_back(fullWord);
    for (const std::string& sym : s.fileSymbols) {
        if (sym == fullWord) continue;
        if (sym.size() > 2 && sym.compare(0, 2, prefix, 0, 2) == 0) {
            cands.push_back(sym);
            if (cands.size() >= 4) break;
        }
    }
    if (cands.size() < 2) {
        for (const std::string& sym : s.fileSymbols) {
            if (sym == fullWord) continue;
            if (!sym.empty() && std::tolower(static_cast<unsigned char>(sym[0])) == std::tolower(static_cast<unsigned char>(prefix[0]))) {
                cands.push_back(sym);
                if (cands.size() >= 3) break;
            }
        }
    }
    if (cands.size() < 2) return false;

    std::shuffle(cands.begin(), cands.end(), s.rng);
    int targetIdx = 0;
    for (int i = 0; i < static_cast<int>(cands.size()); ++i) {
        if (cands[i] == fullWord) {
            targetIdx = i;
            break;
        }
    }

    s.popup.active = true;
    s.popup.anchorCol = static_cast<int>(start);
    s.popup.prefixLen = prefixLen;
    s.popup.items = std::move(cands);
    s.popup.kinds.clear();
    for (const std::string& item : s.popup.items) s.popup.kinds.push_back(SymbolKind(item));
    s.popup.selected = 0;
    s.popup.targetIdx = targetIdx;
    s.popup.wordEndPos = endPos;
    s.popup.timer = 0.24 + (s.rng() % 18) * 0.01;
    s.popupCooldown = 6;
    s.needFull = true;
    return true;
}

static bool TryStartGhost(SourceState& s) {
    if (s.ghostActive || s.popup.active || s.ghostCooldown > 0) return false;
    const std::string& line = s.lines.back().text;
    const size_t first = line.find_first_not_of(' ');
    if (first == std::string::npos || line.size() - first < 6) return false;
    if (s.pos >= s.file.size() || s.file[s.pos] == '\n') return false;

    size_t nl = s.file.find('\n', s.pos);
    if (nl == std::string::npos) nl = s.file.size();
    const size_t rem = nl - s.pos;
    if (rem < 9 || rem > 38) return false;
    if ((s.rng() % 100) >= 12) return false;

    s.ghostActive = true;
    s.ghostWait = 0.26 + (s.rng() % 22) * 0.01;
    s.ghostTargetPos = nl;
    s.ghostCooldown = 5;
    s.lineChanged = true;
    return true;
}

static void Type(SourceState& s, double dt, bool allowPopup) {
    if (s.pauseLeft > 0.0) {
        s.pauseLeft -= dt;
        const double progress = 1.0 - (std::max)(0.0, s.pauseLeft) / (std::max)(0.05, s.pauseTotal);
        if (!s.fileSaved && progress >= 0.48) {
            s.fileSaved = true;
            for (SourceLine& ln : s.lines) ln.modified = false;
            s.needFull = true;
        } else if (!s.fileSaved) {
            const int step = static_cast<int>(progress * 24.0);
            if (step != s.lastSpinnerStep) {
                s.lastSpinnerStep = step;
                s.statusOnlyDirty = true;
            }
        }
        if (s.pauseLeft <= 0.0) StartFile(s);
        return;
    }

    if (s.popup.active) {
        s.popup.timer -= dt;
        if (s.popup.timer <= 0.0) {
            if (s.popup.selected < s.popup.targetIdx) {
                ++s.popup.selected;
                s.popup.timer = 0.14;
                s.needFull = true;
            } else {
                const size_t endPos = (std::min)(s.file.size(), s.popup.wordEndPos);
                if (endPos > s.pos) {
                    s.lines.back().text.append(s.file, s.pos, endPos - s.pos);
                    s.pos = endPos;
                }
                s.popup.active = false;
                s.needFull = true;
                s.lineChanged = true;
            }
        }
        return;
    }

    if (s.typoBackspaces > 0) {
        s.typoTimer -= dt;
        if (s.typoTimer <= 0.0) {
            if (!s.lines.back().text.empty()) s.lines.back().text.pop_back();
            --s.typoBackspaces;
            s.typoTimer = 0.07 + (s.rng() % 5) * 0.01;
            s.lineChanged = true;
        }
        return;
    }

    if (s.ghostActive) {
        if (s.ghostWait > 0.0) {
            s.ghostWait -= dt;
            return;
        }
        const double fastSpeed = std::clamp(g_SourceSpeed, 20, 400) * 4.5;
        s.charAccum += dt * fastSpeed;
        while (s.charAccum >= 1.0) {
            s.charAccum -= 1.0;
            if (s.pos >= s.ghostTargetPos || s.pos >= s.file.size() || s.file[s.pos] == '\n') {
                s.ghostActive = false;
                s.charAccum = 0.0;
                break;
            }
            s.lines.back().text += s.file[s.pos++];
            s.lineChanged = true;
        }
        return;
    }

    if (s.thinkLeft > 0.0) {
        s.thinkLeft -= dt;
        return;
    }

    s.charAccum += dt * std::clamp(g_SourceSpeed, 20, 400);
    while (s.charAccum >= 1.0) {
        s.charAccum -= 1.0;
        if (s.pos >= s.file.size()) {
            s.pauseTotal = (std::max)(0.05, static_cast<double>(g_SourcePause));
            s.pauseLeft = s.pauseTotal;
            s.fileSaved = s.pauseTotal < 0.4;
            s.lastSpinnerStep = -1;
            s.charAccum = 0.0;
            s.needFull = true;
            return;
        }
        const char c = s.file[s.pos];
        if (std::isalpha(static_cast<unsigned char>(c)) &&
            static_cast<int>(s.rng() % 100) < std::clamp(g_SourceTypo, 0, 10)) {
            s.lines.back().text += NearbyKey(c, s.rng);
            s.typoBackspaces = 1;
            // Occasional 2-char overshoot before noticing and backspacing.
            if (s.pos + 1 < s.file.size() && s.file[s.pos + 1] >= ' ' && (s.rng() % 100) < 30) {
                s.lines.back().text += s.file[s.pos + 1];
                s.typoBackspaces = 2;
            }
            s.typoTimer = 0.16 + (s.rng() % 14) * 0.01;
            s.lineChanged = true;
            s.charAccum = 0.0;
            return;
        }

        ++s.pos;
        if (c == '\n') {
            NewLine(s);
            while (s.pos < s.file.size() && s.file[s.pos] == ' ') {
                s.lines.back().text += ' ';
                ++s.pos;
            }
            // Brief natural hesitation before starting a new top-level block or comment.
            if (s.pos < s.file.size() && (s.file[s.pos] == '/' || s.file[s.pos] == '\n') && (s.rng() % 100) < 35) {
                s.thinkLeft = 0.14 + (s.rng() % 18) * 0.01;
                s.charAccum = 0.0;
                return;
            }
        } else {
            s.lines.back().text += c;
            s.lineChanged = true;
            if (allowPopup && (std::isalnum(static_cast<unsigned char>(c)) || c == '_') && TryStartPopup(s)) {
                s.charAccum = 0.0;
                return;
            }
            if ((c == ' ' || c == '(' || c == '=') && TryStartGhost(s)) {
                s.charAccum = 0.0;
                return;
            }
            if ((c == ';' || c == '{' || c == '}') && (s.rng() % 100) < 40) {
                s.thinkLeft = 0.06 + (s.rng() % 9) * 0.01;
                s.charAccum = 0.0;
                return;
            }
        }
    }
}

static void DrawChars(SourceState& s, int col, int row, int maxCols, const char* text, size_t len, uint32_t rgb) {
    for (size_t i = 0; i < len && col + static_cast<int>(i) < maxCols; ++i) {
        const char c = text[i];
        if (c > ' ' && c < 127) s.atlas.Draw(s.canvas, (col + static_cast<int>(i)) * s.charW, row * s.charH, c - ' ', rgb);
    }
}

static void DrawCharsPx(SourceState& s, int x, int y, int maxX, const char* text, size_t len, uint32_t rgb) {
    for (size_t i = 0; i < len && x + static_cast<int>(i + 1) * s.charW <= maxX; ++i) {
        const char c = text[i];
        if (c > ' ' && c < 127) s.atlas.Draw(s.canvas, x + static_cast<int>(i) * s.charW, y, c - ' ', rgb);
    }
}

static int FindMatchingOpen(const std::string& text) {
    if (text.empty()) return -1;
    const char close = text.back();
    char open = 0;
    if (close == ')') open = '(';
    else if (close == '}') open = '{';
    else if (close == ']') open = '[';
    else return -1;
    int depth = 0;
    for (int i = static_cast<int>(text.size()) - 1; i >= 0; --i) {
        if (text[static_cast<size_t>(i)] == close) ++depth;
        else if (text[static_cast<size_t>(i)] == open) {
            --depth;
            if (depth == 0) return i;
        }
    }
    return -1;
}

static void DrawTabBar(SourceState& s, int width, const Palette& pal) {
    s.canvas.FillRect(0, 0, width, s.charH, pal.tabBarBg);
    int x = 0;
    for (size_t i = 0; i < s.recentTabs.size(); ++i) {
        const int idx = s.recentTabs[i];
        const bool active = idx == s.fileIndex;
        char tab[64];
        const char* mark = (active && !s.fileSaved) ? "*" : " ";
        const int n = snprintf(tab, sizeof(tab), " %s %s ", mark, SOURCE_NAMES[idx]);
        const int tabW = n * s.charW;
        if (x + tabW > width && i > 0) break;
        s.canvas.FillRect(x, 0, (std::min)(tabW, width - x), s.charH, active ? pal.tabActiveBg : pal.tabInactiveBg);
        if (active) {
            s.canvas.FillRect(x, 0, (std::min)(tabW, width - x), 2, pal.tabAccent);
        }
        DrawCharsPx(s, x, 0, width, tab, static_cast<size_t>(n), active ? pal.header : pal.tabInactiveFg);
        x += tabW;
        if (x < width) s.canvas.FillRect(x, 2, 1, (std::max)(1, s.charH - 4), pal.gutterSep);
        x += 1;
    }
    char counter[32];
    const int n = snprintf(counter, sizeof(counter), " %d/%d C++ ", s.fileIndex + 1, SOURCE_COUNT);
    const int rw = n * s.charW;
    if (width - rw > x + s.charW) {
        DrawCharsPx(s, width - rw, 0, width, counter, static_cast<size_t>(n), pal.tabInactiveFg);
    }
}

static void DrawStatusBar(SourceState& s, int width, int height, const Palette& pal) {
    if (!HasStatusBar(s)) return;
    const int y = (s.rows - 1) * s.charH;
    const int h = (std::max)(s.charH, height - y);
    s.canvas.FillRect(0, y, width, h, pal.statusBg);
    s.canvas.FillRect(0, y, width, 1, pal.gutterSep);

    // Branch pill on the left.
    const char* branch = " main ";
    const int branchW = 6 * s.charW;
    s.canvas.FillRect(0, y, branchW, h, pal.statusAccent);
    DrawCharsPx(s, 0, y, width, branch, 6, 0xFFFFFF);

    int leftX = branchW + s.charW;
    char stateBuf[64];
    int stateLen = 0;
    uint32_t stateFg = pal.statusText;
    if (s.pauseLeft > 0.0) {
        if (s.fileSaved) {
            stateLen = snprintf(stateBuf, sizeof(stateBuf), " Build OK  0 err  0 warn ");
            const int pillW = stateLen * s.charW;
            s.canvas.FillRect(leftX, y, (std::min)(pillW, width - leftX), h, pal.statusOk);
            stateFg = 0xFFFFFF;
        } else {
            static const char SPIN[4] = { '|', '/', '-', '\\' };
            const char sp = SPIN[(std::max)(0, s.lastSpinnerStep) & 3];
            stateLen = snprintf(stateBuf, sizeof(stateBuf), "[%c] Compiling %s...", sp, SOURCE_NAMES[s.fileIndex]);
            stateFg = pal.header;
        }
    } else {
        stateLen = snprintf(stateBuf, sizeof(stateBuf), "0 err  0 warn");
        stateFg = pal.tabInactiveFg;
    }
    DrawCharsPx(s, leftX, y, width, stateBuf, static_cast<size_t>(stateLen), stateFg);

    // Right-aligned cursor location and progress.
    const int ln = s.lines.empty() ? 1 : s.lines.back().number;
    const int col = s.lines.empty() ? 1 : static_cast<int>(s.lines.back().text.size()) + 1;
    const int pct = s.file.empty() ? 100 : static_cast<int>((s.pos * 100) / s.file.size());
    char rightBuf[64];
    const int rLen = snprintf(rightBuf, sizeof(rightBuf), " Ln %d, Col %d   %3d%%   UTF-8   C++20 ", ln, col, pct);
    const int rW = rLen * s.charW;
    if (width - rW > leftX + stateLen * s.charW + s.charW) {
        DrawCharsPx(s, width - rW, y, width, rightBuf, static_cast<size_t>(rLen), pal.statusText);
    }
}

static void DrawMinimap(SourceState& s, int width, int height, int minimapW, const Palette& pal) {
    if (minimapW <= 0) return;
    const int x0 = width - minimapW;
    const int y0 = s.charH;
    const int y1 = HasStatusBar(s) ? (s.rows - 1) * s.charH : height;
    const int mapH = y1 - y0;
    if (mapH <= 4) return;

    s.canvas.FillRect(x0, y0, minimapW, mapH, pal.minimapBg);
    s.canvas.FillRect(x0, y0, 1, mapH, pal.gutterSep);

    const int typedLines = s.lines.empty() ? 0 : s.lines.back().number;
    const int firstVis = s.lines.empty() ? 1 : s.lines.front().number;
    const int visCount = static_cast<int>(s.lines.size());

    const int stride = 3;
    const int maxRows = (std::max)(1, mapH / stride);
    const int startLine = (std::max)(0, typedLines - maxRows);
    const int endLine = (std::min)(static_cast<int>(s.minimap.size()), typedLines);

    // Viewport highlight box.
    const int vpTop = y0 + (std::max)(0, (firstVis - 1) - startLine) * stride;
    const int vpH = (std::min)(y1 - vpTop, (std::max)(stride, visCount * stride));
    if (vpH > 0) s.canvas.FillRect(x0 + 1, vpTop, minimapW - 1, vpH, pal.minimapView);

    const int innerW = minimapW - 8;
    const int cellW = (std::max)(1, innerW / MINIMAP_BUCKETS);
    for (int ln = startLine; ln < endLine; ++ln) {
        const int py = y0 + (ln - startLine) * stride;
        if (py + 2 > y1) break;
        const MinimapRow& mr = s.minimap[static_cast<size_t>(ln)];
        for (int b = 0; b < MINIMAP_BUCKETS; ++b) {
            const uint8_t tok = mr.buckets[static_cast<size_t>(b)];
            if (tok == TokNone) continue;
            const int px = x0 + 4 + b * cellW;
            if (px + cellW >= width - 2) break;
            const uint32_t col = ScaleRgb(pal.tokens[tok], 145);
            s.canvas.FillRect(px, py, (std::max)(1, cellW), 2, col);
        }
    }

    // Subtle scroll thumb on the far right edge.
    const int total = (std::max)(1, s.totalFileLines);
    const int thumbH = (std::max)(12, (mapH * visCount) / (std::max)(visCount, total));
    const int thumbY = y0 + ((mapH - thumbH) * (std::min)(typedLines, total)) / total;
    s.canvas.FillRect(width - 3, thumbY, 2, thumbH, pal.gutter);
}

static void DrawLine(SourceState& s, int row, int codeCols, int codeRightX, const SourceLine& line,
                     bool current, const Palette& pal) {
    const int y = row * s.charH;
    s.canvas.FillRect(0, y, codeRightX, s.charH, current ? pal.activeLine : pal.bg);

    int col = 0;
    if (g_SourceLineNumbers) {
        char num[16];
        const int n = snprintf(num, sizeof(num), "%4d", line.number);
        DrawChars(s, 0, row, codeCols, num, static_cast<size_t>(n), current ? pal.gutterActive : pal.gutter);
        const int barX = 4 * s.charW + (std::max)(2, s.charW / 2);
        if (line.modified) {
            s.canvas.FillRect(barX, y + 1, 2, (std::max)(1, s.charH - 2), pal.gitAdd);
        }
        s.canvas.FillRect(GUTTER_COLS * s.charW - 2, y, 1, s.charH, pal.gutterSep);
        col = GUTTER_COLS;
    }

    // Subtle vertical indent guides at every 4 leading spaces.
    size_t leading = 0;
    while (leading < line.text.size() && line.text[leading] == ' ') ++leading;
    for (size_t sp = 4; sp <= leading; sp += 4) {
        const int gx = (col + static_cast<int>(sp) - 4) * s.charW + 1;
        if (gx < codeRightX) s.canvas.FillRect(gx, y, 1, s.charH, pal.indentGuide);
    }

    // Matching bracket highlight on the active line.
    if (current && !line.text.empty()) {
        const int matchPos = FindMatchingOpen(line.text);
        if (matchPos >= 0) {
            const int openCol = col + matchPos;
            const int closeCol = col + static_cast<int>(line.text.size()) - 1;
            if (openCol < codeCols) s.canvas.FillRect(openCol * s.charW, y, s.charW, s.charH, pal.matchBg);
            if (closeCol < codeCols) s.canvas.FillRect(closeCol * s.charW, y, s.charW, s.charH, pal.matchBg);
        }
    }

    bool inComment = line.startsInComment;
    TokenizeLine(line.text, inComment, s.tokens);
    for (size_t i = 0; i < line.text.size() && col + static_cast<int>(i) < codeCols; ++i) {
        const char c = line.text[i];
        if (c > ' ' && c < 127) {
            s.atlas.Draw(s.canvas, (col + static_cast<int>(i)) * s.charW, y, c - ' ', pal.tokens[s.tokens[i]]);
        }
    }

    // Inline dim ghost text suggestion ahead of the cursor.
    if (current && s.ghostActive && s.pos < s.ghostTargetPos && s.ghostTargetPos <= s.file.size()) {
        const int gx = col + static_cast<int>(line.text.size());
        const size_t glen = s.ghostTargetPos - s.pos;
        DrawChars(s, gx, row, codeCols, s.file.data() + s.pos, glen, pal.ghost);
    }

    if (current && s.cursorOn) {
        const int cx = col + static_cast<int>(line.text.size());
        if (cx < codeCols) {
            const int cw = (s.ghostActive || s.popup.active) ? 2 : (std::max)(2, s.charW);
            s.canvas.FillRect(cx * s.charW, y + 1, cw, (std::max)(2, s.charH - 2), pal.cursor);
        }
    }
}

static void DrawPopup(SourceState& s, int currentRow, int codeRightX, int height, const Palette& pal) {
    if (!s.popup.active || s.popup.items.empty()) return;
    const int gutterCols = g_SourceLineNumbers ? GUTTER_COLS : 0;
    size_t maxLen = 10;
    for (const std::string& item : s.popup.items) maxLen = (std::max)(maxLen, item.size());

    const int itemCount = static_cast<int>(s.popup.items.size());
    const int boxW = static_cast<int>(maxLen + 6) * s.charW + 8;
    const int boxH = itemCount * s.charH + 4;
    const int maxBottom = HasStatusBar(s) ? (s.rows - 1) * s.charH : height;

    int x0 = (gutterCols + s.popup.anchorCol) * s.charW - 2;
    if (x0 + boxW + 4 > codeRightX) x0 = (std::max)(gutterCols * s.charW, codeRightX - boxW - 4);
    int y0 = (currentRow + 1) * s.charH + 2;
    if (y0 + boxH > maxBottom) y0 = (std::max)(s.charH + 2, currentRow * s.charH - boxH - 2);

    // Shadow, border, and panel background.
    s.canvas.FillRect(x0 + 3, y0 + 3, boxW, boxH, 0x050609);
    s.canvas.FillRect(x0, y0, boxW, boxH, pal.popupBorder);
    s.canvas.FillRect(x0 + 1, y0 + 1, boxW - 2, boxH - 2, pal.popupBg);

    for (int i = 0; i < itemCount; ++i) {
        const int iy = y0 + 2 + i * s.charH;
        const bool sel = i == s.popup.selected;
        if (sel) s.canvas.FillRect(x0 + 2, iy, boxW - 4, s.charH, pal.popupSel);

        const uint8_t kind = s.popup.kinds[static_cast<size_t>(i)];
        const char* badge = kind == 1 ? "fn" : (kind == 2 ? "ty" : "vr");
        const uint32_t badgeCol = kind == 1 ? pal.tokens[TokFunc]
                                : (kind == 2 ? pal.tokens[TokType] : pal.tokens[TokConstant]);
        DrawCharsPx(s, x0 + 4, iy, x0 + boxW - 4, badge, 2, badgeCol);

        const std::string& word = s.popup.items[static_cast<size_t>(i)];
        const int tx = x0 + 4 + 3 * s.charW;
        const size_t pLen = (std::min)(word.size(), static_cast<size_t>(s.popup.prefixLen));
        DrawCharsPx(s, tx, iy, x0 + boxW - 4, word.data(), pLen, pal.header);
        if (word.size() > pLen) {
            DrawCharsPx(s, tx + static_cast<int>(pLen) * s.charW, iy, x0 + boxW - 4,
                        word.data() + pLen, word.size() - pLen, sel ? 0xFFFFFF : pal.tokens[TokText]);
        }
    }
}

} // namespace

void RenderSource(const Frame& frame, ScreenData* data) {
    const int width = frame.width;
    const int height = frame.height;
    if (width <= 0 || height <= 0 || !data) return;
    auto& s = data->GetCustomState<SourceState>(SOURCE_ID);

    const int fontPx = data->isPreview ? 9 : (std::max)(10, g_TextSize - 2);
    if (s.fontPx != fontPx) {
        FontSpec font = TerminalFont(fontPx);
        font.quality = FontQuality::ClearType;
        const FontMetrics fm = MeasureFont(font);
        s.charW = (std::max)(4, fm.charWidth);
        s.charH = (std::max)(8, fm.height);
        s.atlas.Build(font, L' ', 95);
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
    if (s.lastTheme != g_SourceTheme || s.lastColors != g_SourceColors || s.lastLineNumbers != g_SourceLineNumbers) {
        s.lastTheme = g_SourceTheme;
        s.lastColors = g_SourceColors;
        s.lastLineNumbers = g_SourceLineNumbers;
        s.needFull = true;
    }
    if (s.fileIndex < 0) {
        StartFile(s);
        s.lastTick = NowMs();
    }

    const Palette pal = MakePalette();
    const uint64_t now = NowMs();
    const double dt = std::clamp(static_cast<double>(now - s.lastTick) / 1000.0, 0.0, 0.2);
    s.lastTick = now;
    Type(s, dt, !data->isPreview);

    const bool cursorOn = ((now / 530) & 1) == 0;
    if (cursorOn != s.cursorOn) {
        s.cursorOn = cursorOn;
        s.lineChanged = true;
    }

    const int minimapW = MinimapWidth(s, data, width);
    const int codeRightX = width - minimapW;
    const int codeCols = (std::max)(1, codeRightX / s.charW);

    s.canvas.Begin(frame, 0, 0, width, height);
    const bool full = s.needFull || data->fullRedraw;
    const int currentRow = static_cast<int>(s.lines.size()); // row 0 is the tab bar

    if (full) {
        s.canvas.Clear(pal.bg);
        DrawTabBar(s, width, pal);
        for (size_t i = 0; i < s.lines.size(); ++i) {
            DrawLine(s, static_cast<int>(i) + 1, codeCols, codeRightX, s.lines[i], i + 1 == s.lines.size(), pal);
        }
        DrawMinimap(s, width, height, minimapW, pal);
        DrawPopup(s, currentRow, codeRightX, height, pal);
        DrawStatusBar(s, width, height, pal);
    } else if (s.lineChanged && !s.popup.active) {
        data->MarkClean();
        const int y = currentRow * s.charH;
        DrawLine(s, currentRow, codeCols, codeRightX, s.lines.back(), true, pal);
        data->MarkDirty(IRect{ 0, y, codeRightX, y + s.charH });
    } else if (s.statusOnlyDirty && HasStatusBar(s)) {
        data->MarkClean();
        const int y = (s.rows - 1) * s.charH;
        DrawStatusBar(s, width, height, pal);
        data->MarkDirty(IRect{ 0, y, width, height });
    } else {
        data->MarkClean();
    }

    s.needFull = false;
    s.lineChanged = false;
    s.statusOnlyDirty = false;
}

REGISTER_SCREENSAVER(
    SOURCE_ID,
    L"Scrolling Source Code",
    "source",
    { "source", "code" },
    WRAP_FRAME(RenderSource),
    GetSourceSettings(),
    true
);