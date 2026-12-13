#pragma once
#include <cstdint>
#include <cstring>
#include <string>

enum class FontQuality : uint8_t { Default, Antialiased, ClearType };
enum class FontFamily : uint8_t { FixedModern, Swiss };
enum class FontCharset : uint8_t { Default, Ansi, ShiftJis };

// A font as renderers ask for it. On Windows it maps one to one onto CreateFont, so text
// renders exactly as before; other platforms map it onto the bundled font.
struct FontSpec {
    int height = 0; // CreateFont convention: > 0 cell height, < 0 character height
    int weight = 400;
    FontQuality quality = FontQuality::Default;
    FontFamily family = FontFamily::FixedModern;
    FontCharset charset = FontCharset::Default;
    const char* face = "Consolas";

    bool operator==(const FontSpec& o) const {
        return height == o.height && weight == o.weight && quality == o.quality && family == o.family &&
               charset == o.charset && std::strcmp(face, o.face) == 0;
    }
    bool operator!=(const FontSpec& o) const { return !(*this == o); }
};

// The monospace terminal font most text renderers share.
inline FontSpec TerminalFont(int height) {
    FontSpec f;
    f.height = height;
    return f;
}

// Proportional sans-serif face for app UI text: Segoe UI on Windows, the bundled DejaVu Sans elsewhere.
#ifdef _WIN32
constexpr const char* kUiFontFace = "Segoe UI";
#else
constexpr const char* kUiFontFace = "DejaVu Sans";
#endif

// UI font with `px` pixel em height; weight 600 and up is bold.
inline FontSpec UiFont(int px, int weight = 400) {
    FontSpec f;
    f.height = -px;
    f.weight = weight;
    f.quality = FontQuality::Antialiased;
    f.family = FontFamily::Swiss;
    f.face = kUiFontFace;
    return f;
}

struct FontMetrics {
    int charWidth = 0;       // average character width
    int height = 0;          // cell height
    int ascent = 0;
    int internalLeading = 0;
};

// Metrics of the font, cached per thread.
FontMetrics MeasureFont(const FontSpec& spec);

// Width and height of `text` with lines split at '\n', measured the way GDI's DrawText lays it out.
void MeasureText(const FontSpec& spec, const std::string& text, int& w, int& h);

// Width and height of a cols x rows block of spaces, measured the way GDI's DrawText lays out
// rows joined with '\n'.
void MeasureTextBlock(const FontSpec& spec, int cols, int rows, int& w, int& h);
