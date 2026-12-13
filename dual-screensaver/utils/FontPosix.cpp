// Linux and macOS backend of Font.h and GlyphAtlas::Build: glyphs come from the bundled
// DejaVu Sans Mono (assets/fonts), rasterized with stb_truetype, so text looks the same on every
// machine. DUALSAVER_FONT / DUALSAVER_FONT_BOLD name other font files to use instead. Characters
// the font lacks come from a bundled katakana subset of M PLUS 1 Code (the Matrix rain), and
// anything neither font has is left blank instead of drawn as a box. FontSpecs naming kUiFontFace
// get a bundled Latin subset of DejaVu Sans instead, for the settings window.
#include "Font.h"
#include "GlyphAtlas.h"
#include "AssetsEmbedded.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
#include "stb_truetype.h"

namespace {

struct LoadedFont {
    std::vector<unsigned char> bytes;
    stbtt_fontinfo info{};
    bool ok = false;
};

LoadedFont LoadFont(const char* envName, const uint8_t* begin, const uint8_t* end) {
    LoadedFont f;
    if (const char* path = envName ? std::getenv(envName) : nullptr; path && *path) {
        std::ifstream in(path, std::ios::binary);
        f.bytes.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    }
    if (f.bytes.empty()) f.bytes.assign(begin, end);
    const int offset = stbtt_GetFontOffsetForIndex(f.bytes.data(), 0);
    f.ok = offset >= 0 && stbtt_InitFont(&f.info, f.bytes.data(), offset);
    return f;
}

struct Fonts {
    LoadedFont regular, bold, kana, ui, uiBold;
};

const Fonts& LoadedFonts() {
    static std::once_flag once;
    static Fonts fonts;
    std::call_once(once, [] {
        fonts.regular = LoadFont("DUALSAVER_FONT", ds_font_regular_begin, ds_font_regular_end);
        fonts.bold = LoadFont("DUALSAVER_FONT_BOLD", ds_font_bold_begin, ds_font_bold_end);
        fonts.kana = LoadFont(nullptr, ds_font_kana_begin, ds_font_kana_end);
        fonts.ui = LoadFont(nullptr, ds_font_ui_begin, ds_font_ui_end);
        fonts.uiBold = LoadFont(nullptr, ds_font_ui_bold_begin, ds_font_ui_bold_end);
    });
    return fonts;
}

const LoadedFont& FontFor(const FontSpec& spec) {
    const Fonts& fonts = LoadedFonts();
    const bool bold = spec.weight >= 600;
    if (std::strcmp(spec.face, kUiFontFace) == 0 && fonts.ui.ok) return (bold && fonts.uiBold.ok) ? fonts.uiBold : fonts.ui;
    return (bold && fonts.bold.ok) ? fonts.bold : fonts.regular;
}

// Where a character's glyph comes from; `info` is null when no bundled font has it.
struct GlyphSource {
    const stbtt_fontinfo* info = nullptr;
    float scale = 0.0f;
};

// Font scaled to a FontSpec, with metrics rounded to whole pixels the way GDI reports them.
struct ScaledFont {
    const LoadedFont* font = nullptr;
    const LoadedFont* fallback = nullptr;
    float scale = 0.0f;
    float fallbackScale = 0.0f;  // same em size as `font`
    FontMetrics metrics;

    explicit ScaledFont(const FontSpec& spec) : font(&FontFor(spec)), fallback(&LoadedFonts().kana) {
        const int requested = spec.height == 0 ? 16 : spec.height;
        if (!font->ok) {
            const int h = std::abs(requested);
            metrics = { std::max(1, h / 2), h, h * 4 / 5, 0 };
            return;
        }
        // > 0: cell height (ascent + descent); < 0: em height, as CreateFont reads them.
        scale = requested > 0 ? stbtt_ScaleForPixelHeight(&font->info, static_cast<float>(requested))
                              : stbtt_ScaleForMappingEmToPixels(&font->info, static_cast<float>(-requested));
        int ascent = 0, descent = 0, lineGap = 0;
        stbtt_GetFontVMetrics(&font->info, &ascent, &descent, &lineGap);
        metrics.ascent = static_cast<int>(std::lround(ascent * scale));
        metrics.height = metrics.ascent + static_cast<int>(std::lround(-descent * scale));
        // Em height in pixels: scale divided by the scale of a 1-pixel em.
        const int em = static_cast<int>(std::lround(scale / stbtt_ScaleForMappingEmToPixels(&font->info, 1.0f)));
        metrics.internalLeading = std::max(0, metrics.height - em);
        if (fallback->ok) {
            fallbackScale = stbtt_ScaleForMappingEmToPixels(&fallback->info, scale / stbtt_ScaleForMappingEmToPixels(&font->info, 1.0f));
        }
        metrics.charWidth = Advance('x');
    }

    GlyphSource Source(int codepoint) const {
        if (font->ok && stbtt_FindGlyphIndex(&font->info, codepoint) != 0) return { &font->info, scale };
        if (fallback->ok && stbtt_FindGlyphIndex(&fallback->info, codepoint) != 0) return { &fallback->info, fallbackScale };
        return {};
    }

    int Advance(int codepoint) const {
        const GlyphSource src = Source(codepoint);
        if (!src.info) return metrics.charWidth;
        int advance = 0, lsb = 0;
        stbtt_GetCodepointHMetrics(src.info, codepoint, &advance, &lsb);
        return static_cast<int>(std::lround(advance * src.scale));
    }
};

} // namespace

FontMetrics MeasureFont(const FontSpec& spec) {
    thread_local std::vector<std::pair<FontSpec, FontMetrics>> cache;
    for (const auto& entry : cache) {
        if (entry.first == spec) return entry.second;
    }
    const FontMetrics m = ScaledFont(spec).metrics;
    if (cache.size() >= 32) cache.clear();
    cache.emplace_back(spec, m);
    return m;
}

void MeasureText(const FontSpec& spec, const std::string& text, int& w, int& h) {
    const ScaledFont f(spec);
    int lineW = 0, lines = text.empty() ? 0 : 1;
    w = 0;
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '\n') {
            if (i + 1 < text.size()) ++lines;
            lineW = 0;
            continue;
        }
        lineW += f.Advance(static_cast<unsigned char>(text[i]));
        w = std::max(w, lineW);
    }
    h = lines * f.metrics.height;
}

void MeasureTextBlock(const FontSpec& spec, int cols, int rows, int& w, int& h) {
    const ScaledFont f(spec);
    w = cols * f.Advance(' ');
    h = rows * f.metrics.height;
}

void GlyphAtlas::Build(const FontSpec& spec, wchar_t first, int count) {
    const ScaledFont f(spec);
    advances.assign(count, 0);
    int maxW = 0;
    for (int g = 0; g < count; ++g) {
        advances[g] = f.Advance(first + g);
        maxW = std::max(maxW, advances[g]);
    }
    firstChar = first;  // NOLINT(bugprone-signed-char-misuse): a wchar_t code point, not a char
    pad = f.metrics.height / 4 + 1;
    cellW = maxW + pad * 2;
    cellH = f.metrics.height + pad * 2;
    glyphCount = count;

    const size_t tilePixels = static_cast<size_t>(cellW) * cellH;
    coverage.assign(static_cast<size_t>(count) * tilePixels, 0);
    bounds.assign(count, Bounds{ 0, 0, 0, 0 });
    if (!f.font->ok) return;

    std::vector<unsigned char> mask;
    for (int g = 0; g < count; ++g) {
        const GlyphSource src = f.Source(first + g);
        if (!src.info) continue;
        int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
        stbtt_GetCodepointBitmapBox(src.info, first + g, src.scale, src.scale, &x0, &y0, &x1, &y1);
        const int gw = x1 - x0, gh = y1 - y0;
        if (gw <= 0 || gh <= 0) continue;
        mask.assign(static_cast<size_t>(gw) * gh, 0);
        stbtt_MakeCodepointBitmap(src.info, mask.data(), gw, gh, gw, src.scale, src.scale, first + g);

        uint32_t* tile = coverage.data() + static_cast<size_t>(g) * tilePixels;
        Bounds b = { cellW, cellH, 0, 0 };
        for (int y = 0; y < gh; ++y) {
            const int ty = pad + f.metrics.ascent + y0 + y;
            if (ty < 0 || ty >= cellH) continue;
            for (int x = 0; x < gw; ++x) {
                const int tx = pad + x0 + x;
                const uint32_t v = mask[static_cast<size_t>(y) * gw + x];
                if (tx < 0 || tx >= cellW || v == 0) continue;
                tile[static_cast<size_t>(ty) * cellW + tx] = (v << 16) | (v << 8) | v;
                b.x0 = std::min(b.x0, tx);
                b.y0 = std::min(b.y0, ty);
                b.x1 = std::max(b.x1, tx + 1);
                b.y1 = std::max(b.y1, ty + 1);
            }
        }
        if (b.x0 < b.x1) bounds[g] = b;
    }
}
