#include "ScreensaverRegistry.h"
#include "ScreenData.h"
#include "PixelCanvas.h"
#include "GlyphAtlas.h"
#include "Font.h"
#include "Clock.h"
#include "Random.h"
#include "settings/ShellsSettings.h"
#include <algorithm>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace {

constexpr int SHELLS_ID = 47;
constexpr int MAX_SHELL_LINES = 28;

enum class ShellKind : uint8_t {
    HexDump = 0,
    NetSniff,
    BuildLog,
    Progress,
    AsmTrace,
};

struct ShellLine {
    char prefix[20] = {};
    char body[56] = {};
    uint8_t prefixTone = 0; // 0=dim, 1=accent, 2=warn, 3=ok
    uint8_t bodyTone = 0;
    int barPct = -1;        // >= 0 draws a graphical progress bar
};

struct PopupShell {
    bool active = false;
    int x = 0;
    int y = 0;
    int w = 0;
    int h = 0;
    ShellKind kind = ShellKind::HexDump;
    char title[48] = {};
    char pidTag[16] = {};
    std::vector<ShellLine> lines;
    float age = 0.0f;
    float life = 3.0f;
    float scrollAccum = 0.0f;
    float scrollRate = 16.0f;
    int progressPct = 0;
    uint32_t seq = 0;
    uint8_t themeIdx = 0;
};

struct ShellsState {
    int frameW = 0;
    int frameH = 0;
    int fontPx = 0;
    int charW = 8;
    int charH = 15;
    GlyphAtlas atlas;
    PixelCanvas canvas;
    std::vector<PopupShell> pool;
    uint64_t lastTick = 0;
    float spawnTimer = 0.0f;
    bool hadActive = false;
};

inline uint32_t PremulARGB(uint8_t a, uint8_t r, uint8_t g, uint8_t b) {
    const uint32_t pa = a;
    const uint32_t pr = (static_cast<uint32_t>(r) * pa + 127) / 255;
    const uint32_t pg = (static_cast<uint32_t>(g) * pa + 127) / 255;
    const uint32_t pb = (static_cast<uint32_t>(b) * pa + 127) / 255;
    return (pa << 24) | (pr << 16) | (pg << 8) | pb;
}

inline void BlendPixel(uint32_t& dst, uint32_t srcPremul) {
    const uint32_t sa = srcPremul >> 24;
    if (sa == 0) return;
    if (sa == 255) {
        dst = srcPremul;
        return;
    }
    const uint32_t inv = 255 - sa;
    const uint32_t da = dst >> 24;
    const uint32_t dr = (dst >> 16) & 0xFF;
    const uint32_t dg = (dst >> 8) & 0xFF;
    const uint32_t db = dst & 0xFF;

    const uint32_t sr = (srcPremul >> 16) & 0xFF;
    const uint32_t sg = (srcPremul >> 8) & 0xFF;
    const uint32_t sb = srcPremul & 0xFF;

    const uint32_t oa = (std::min)(255u, sa + ((da * inv + 127) / 255));
    const uint32_t or_ = (std::min)(255u, sr + ((dr * inv + 127) / 255));
    const uint32_t og = (std::min)(255u, sg + ((dg * inv + 127) / 255));
    const uint32_t ob = (std::min)(255u, sb + ((db * inv + 127) / 255));
    dst = (oa << 24) | (or_ << 16) | (og << 8) | ob;
}

struct ShellTheme {
    uint8_t brR, brG, brB;
    uint8_t dimR, dimG, dimB;
    uint8_t txtR, txtG, txtB;
    uint8_t hiR, hiG, hiB;
};

ShellTheme GetTheme(int mode, uint8_t idx) {
    if (mode == 3) mode = idx % 3;
    switch (mode) {
    case 1: // Cyber Cyan
        return { 65, 215, 255, 75, 130, 155, 195, 235, 245, 110, 245, 255 };
    case 2: // Amber Terminal
        return { 255, 175, 55, 150, 105, 45, 245, 210, 145, 255, 200, 80 };
    default: // Hacker Green
        return { 55, 225, 120, 70, 135, 95, 185, 235, 200, 90, 255, 150 };
    }
}

void DrawAtlasText(const ShellsState& s, PixelCanvas& canvas, int x, int y, const char* text,
                   uint32_t rgb, int cx0, int cy0, int cx1, int cy1) {
    int penX = x;
    for (int i = 0; text[i]; ++i) {
        const unsigned char uc = static_cast<unsigned char>(text[i]);
        if (uc < 32 || uc >= 127) continue;
        const int idx = uc - 32;
        if (penX >= cx1) break;
        s.atlas.DrawBlendClipped(canvas, penX, y, idx, rgb, cx0, cy0, cx1, cy1);
        penX += s.atlas.Advance(idx);
    }
}

void FillRectPremul(const Frame& f, int x0, int y0, int x1, int y1, uint32_t col) {
    const int cx0 = (std::max)(0, x0);
    const int cy0 = (std::max)(0, y0);
    const int cx1 = (std::min)(f.width, x1);
    const int cy1 = (std::min)(f.height, y1);
    for (int y = cy0; y < cy1; ++y) {
        uint32_t* row = f.Row(y);
        for (int x = cx0; x < cx1; ++x) {
            if ((row[x] >> 24) == 0) row[x] = col;
            else BlendPixel(row[x], col);
        }
    }
}

void DrawCircle(const Frame& f, int cx, int cy, int rad, uint32_t col) {
    const int r2 = rad * rad;
    const int x0 = (std::max)(0, cx - rad);
    const int y0 = (std::max)(0, cy - rad);
    const int x1 = (std::min)(f.width - 1, cx + rad);
    const int y1 = (std::min)(f.height - 1, cy + rad);
    for (int y = y0; y <= y1; ++y) {
        uint32_t* row = f.Row(y);
        const int dy = y - cy;
        for (int x = x0; x <= x1; ++x) {
            const int dx = x - cx;
            if (dx * dx + dy * dy <= r2) {
                BlendPixel(row[x], col);
            }
        }
    }
}

void GenerateLine(PopupShell& sh, ShellLine& out) {
    const uint32_t seq = ++sh.seq;
    const int r1 = Rand() % 256;
    const int r2 = Rand() % 256;
    const int r3 = Rand() % 256;
    const int r4 = Rand() % 256;
    out.barPct = -1;
    out.prefixTone = 0;
    out.bodyTone = 0;

    switch (sh.kind) {
    case ShellKind::HexDump: {
        const uint32_t addr = 0x7FF80000u + (seq * 16u);
        std::snprintf(out.prefix, sizeof(out.prefix), "0x%08X ", addr);
        std::snprintf(out.body, sizeof(out.body),
            "%02X %02X %02X %02X  %02X %02X %02X %02X  |%c%c%c%c|",
            r1, r2, r3, r4, (r1 ^ 0x5A) & 0xFF, (r2 + 19) & 0xFF, (r3 ^ 0xA5) & 0xFF, (r4 + 7) & 0xFF,
            'a' + (r1 % 26), '0' + (r2 % 10), 'A' + (r3 % 26), '.');
        out.bodyTone = (Rand() % 5 == 0) ? 1 : 0;
        break;
    }
    case ShellKind::NetSniff: {
        static constexpr const char* kProto[] = { "TCP ", "TLS ", "SSH ", "QUIC", "DNS " };
        const char* proto = kProto[Rand() % 5];
        const int ipA = 10 + (Rand() % 220);
        const int ipB = 1 + (Rand() % 250);
        const int port = 1024 + (Rand() % 60000);
        const int len = 64 + (Rand() % 1400);
        const bool warn = (Rand() % 11) == 0;
        std::snprintf(out.prefix, sizeof(out.prefix), "[%s] ", proto);
        out.prefixTone = warn ? 2 : 1;
        std::snprintf(out.body, sizeof(out.body),
            "192.168.%d.%d:%d -> ACK seq=%u len=%d", ipA, ipB, port, seq, len);
        out.bodyTone = warn ? 2 : 0;
        break;
    }
    case ShellKind::BuildLog: {
        static constexpr const char* kMods[] = {
            "net/core/sock.o", "drm/gpu/sched.o", "fs/ext4/inode.o", "crypto/aes256.o",
            "mm/page_alloc.o", "usb/xhci_ring.o", "kernel/signal.o"
        };
        const char* mod = kMods[Rand() % 7];
        const int tag = Rand() % 10;
        if (tag == 0) {
            std::snprintf(out.prefix, sizeof(out.prefix), "[WARN] ");
            out.prefixTone = 2;
            std::snprintf(out.body, sizeof(out.body), "%s: retry frame #%u", mod, seq);
            out.bodyTone = 2;
        } else {
            std::snprintf(out.prefix, sizeof(out.prefix), "[ OK ] ");
            out.prefixTone = 3;
            std::snprintf(out.body, sizeof(out.body), "CC  %s (%d ms)", mod, 4 + (r1 % 45));
            out.bodyTone = (tag < 3) ? 1 : 0;
        }
        break;
    }
    case ShellKind::Progress: {
        sh.progressPct = (sh.progressPct + 5 + (Rand() % 10)) % 104;
        const int pct = (std::min)(100, sh.progressPct);
        const int rate = 18 + (Rand() % 78);
        std::snprintf(out.prefix, sizeof(out.prefix), "SHA256 ");
        out.prefixTone = 1;
        std::snprintf(out.body, sizeof(out.body), "%3d%%  %d.%d MB/s", pct, rate, r1 % 10);
        out.barPct = pct;
        out.bodyTone = pct >= 95 ? 3 : 0;
        break;
    }
    case ShellKind::AsmTrace: {
        static constexpr const char* kOps[] = {
            "mov  rax, [rsp+0x18]", "xor  rdx, rdx", "call sub_7ff6a0", "cmp  eax, 0x0001",
            "jnz  loc_7ff412", "lea  rcx, [rip+0x20]", "syscall ; sys_epoll", "test rbx, rbx"
        };
        const char* op = kOps[Rand() % 8];
        std::snprintf(out.prefix, sizeof(out.prefix), "%04X: ", (seq * 4u) & 0xFFFFu);
        out.prefixTone = 0;
        std::snprintf(out.body, sizeof(out.body), "%s", op);
        out.bodyTone = (Rand() % 4 == 0) ? 1 : 0;
        break;
    }
    }
}

void SpawnShell(PopupShell& sh, int fw, int fh, float speed) {
    static constexpr const char* kTitles[] = {
        "zsh - memdump // /dev/mem",
        "ssh root@10.0.4.21 - tcpdump",
        "ninja -C build/kernel -j16",
        "hashcat -m 1400 -a 3",
        "lldb -p 4820 - disasm"
    };
    const int kindIdx = Rand() % 5;
    const int minW = (std::max)(280, fw / 4);
    const int maxW = (std::max)(minW + 30, fw * 2 / 5);
    const int minH = (std::max)(160, fh / 4);
    const int maxH = (std::max)(minH + 30, fh * 2 / 5);

    const int sw = minW + (Rand() % (maxW - minW + 1));
    const int shH = minH + (Rand() % (maxH - minH + 1));
    const int margin = (std::max)(16, fw / 80);
    const int sx = margin + (Rand() % (std::max)(1, fw - sw - margin * 2));
    const int sy = margin + (Rand() % (std::max)(1, fh - shH - margin * 2));
    const float rLife = (2.2f + static_cast<float>(Rand() % 28) * 0.1f) / speed;
    const float rRate = (11.0f + static_cast<float>(Rand() % 18)) * speed;
    const uint8_t tIdx = static_cast<uint8_t>(Rand() % 6);
    const int pid = 1200 + (Rand() % 8500);

    sh.active = true;
    sh.x = sx;
    sh.y = sy;
    sh.w = sw;
    sh.h = shH;
    sh.kind = static_cast<ShellKind>(kindIdx);
    std::snprintf(sh.title, sizeof(sh.title), "%s", kTitles[kindIdx]);
    std::snprintf(sh.pidTag, sizeof(sh.pidTag), "pid:%d", pid);
    sh.age = 0.0f;
    sh.life = (std::max)(0.9f, rLife);
    sh.scrollAccum = 0.0f;
    sh.scrollRate = rRate;
    sh.progressPct = Rand() % 40;
    sh.seq = static_cast<uint32_t>(Rand() % 500);
    sh.themeIdx = tIdx;

    sh.lines.resize(MAX_SHELL_LINES);
    for (int i = 0; i < MAX_SHELL_LINES; ++i) {
        GenerateLine(sh, sh.lines[i]);
    }
}

void DrawShell(const Frame& f, ShellsState& s, const PopupShell& sh, int themeMode) {
    const float rem = sh.life - sh.age;
    float env = 1.0f;
    float popScale = 1.0f;
    if (sh.age < 0.12f) {
        env = sh.age / 0.12f;
        popScale = 0.88f + 0.12f * env;
    } else if (rem < 0.14f) {
        env = (std::max)(0.0f, rem / 0.14f);
        popScale = 0.92f + 0.08f * env;
    }
    if (env <= 0.02f) return;

    const ShellTheme th = GetTheme(themeMode, sh.themeIdx);
    const int curW = static_cast<int>(sh.w * popScale);
    const int curH = static_cast<int>(sh.h * popScale);
    const int cx = sh.x + sh.w / 2;
    const int cy = sh.y + sh.h / 2;

    const int x0 = (std::max)(0, cx - curW / 2);
    const int y0 = (std::max)(0, cy - curH / 2);
    const int x1 = (std::min)(f.width, cx + curW / 2);
    const int y1 = (std::min)(f.height, cy + curH / 2);
    if (x1 - x0 < 60 || y1 - y0 < 48) return;

    // Lightweight feathered drop shadow along bottom & right edges (no interior overdraw).
    const int shadowPad = (std::max)(4, s.charH / 2);
    for (int sp = 1; sp <= shadowPad; ++sp) {
        const uint8_t sa = static_cast<uint8_t>((70 * (shadowPad - sp + 1)) / shadowPad * env);
        if (sa == 0) continue;
        const uint32_t scol = PremulARGB(sa, 0, 0, 0);
        FillRectPremul(f, x0 + sp + 2, y1 + sp - 1, x1 + sp + 2, y1 + sp, scol);
        FillRectPremul(f, x1 + sp - 1, y0 + sp + 2, x1 + sp, y1 + sp - 1, scol);
    }

    const int titleH = (std::max)(22, s.charH + 10);
    const uint8_t bgAlpha = static_cast<uint8_t>(std::clamp(230.0f * env, 0.0f, 255.0f));
    const uint8_t brAlpha = static_cast<uint8_t>(std::clamp(235.0f * env, 0.0f, 255.0f));

    // Terminal body & titlebar fill with subtle alternating scanlines
    for (int y = y0; y < y1; ++y) {
        uint32_t* row = f.Row(y);
        const bool isBorderY = (y == y0 || y == y1 - 1 || y == y0 + titleH);
        const bool inTitle = y < y0 + titleH;
        const int scan = (!inTitle && (y & 1)) ? -2 : 0;
        const uint32_t bodyCol = PremulARGB(bgAlpha,
            static_cast<uint8_t>(11 + scan),
            static_cast<uint8_t>(15 + scan),
            static_cast<uint8_t>(21 + scan));
        const uint32_t titleCol = PremulARGB(static_cast<uint8_t>(std::min<int>(255, bgAlpha + 12)),
            static_cast<uint8_t>(18 + th.brR / 10),
            static_cast<uint8_t>(22 + th.brG / 10),
            static_cast<uint8_t>(28 + th.brB / 10));
        const uint32_t borderCol = PremulARGB(brAlpha, th.brR, th.brG, th.brB);
        const uint32_t fill = isBorderY ? borderCol : (inTitle ? titleCol : bodyCol);

        if ((row[x0] >> 24) == 0) row[x0] = borderCol;
        else BlendPixel(row[x0], borderCol);
        for (int x = x0 + 1; x < x1 - 1; ++x) {
            if ((row[x] >> 24) == 0) row[x] = fill;
            else BlendPixel(row[x], fill);
        }
        if ((row[x1 - 1] >> 24) == 0) row[x1 - 1] = borderCol;
        else BlendPixel(row[x1 - 1], borderCol);
    }

    // Traffic-light dots in titlebar
    const int dotY = y0 + titleH / 2;
    const int dotR = (std::max)(3, s.charH / 5);
    const uint8_t dotA = static_cast<uint8_t>(240 * env);
    DrawCircle(f, x0 + 12, dotY, dotR, PremulARGB(dotA, 240, 85, 80));
    DrawCircle(f, x0 + 12 + dotR * 3, dotY, dotR, PremulARGB(dotA, 240, 185, 65));
    DrawCircle(f, x0 + 12 + dotR * 6, dotY, dotR, PremulARGB(dotA, 75, 210, 110));

    auto rgbColor = [](uint8_t r, uint8_t g, uint8_t b) -> uint32_t {
        return (static_cast<uint32_t>(r) << 16) | (static_cast<uint32_t>(g) << 8) | b;
    };
    const uint32_t dimRgb = rgbColor(th.dimR, th.dimG, th.dimB);
    const uint32_t txtRgb = rgbColor(th.txtR, th.txtG, th.txtB);
    const uint32_t hiRgb  = rgbColor(th.hiR, th.hiG, th.hiB);
    const uint32_t warnRgb = rgbColor(255, 100, 85);
    const uint32_t okRgb   = rgbColor(90, 245, 145);

    auto toneColor = [&](uint8_t tone) -> uint32_t {
        if (tone == 1) return hiRgb;
        if (tone == 2) return warnRgb;
        if (tone == 3) return okRgb;
        return txtRgb;
    };

    const int titleTextX = x0 + 18 + dotR * 8;
    const int titleTextY = y0 + (titleH - s.charH) / 2;
    const int pidW = static_cast<int>(std::strlen(sh.pidTag)) * s.charW;
    DrawAtlasText(s, s.canvas, titleTextX, titleTextY, sh.title, hiRgb,
                  titleTextX, y0 + 1, x1 - pidW - 14, y0 + titleH);
    DrawAtlasText(s, s.canvas, x1 - pidW - 10, titleTextY, sh.pidTag, dimRgb,
                  x0 + 2, y0 + 1, x1 - 4, y0 + titleH);

    // Body lines
    const int padX = 10;
    const int lineH = s.charH + 2;
    const int bodyTop = y0 + titleH + 6;
    const int bodyBot = y1 - 6;
    const int visLines = (std::max)(1, (bodyBot - bodyTop) / lineH);
    const int startIdx = (std::max)(0, static_cast<int>(sh.lines.size()) - visLines);
    int lastLineY = bodyTop;
    int lastLineEndX = x0 + padX;

    for (int i = 0; i < visLines && (startIdx + i) < static_cast<int>(sh.lines.size()); ++i) {
        const ShellLine& ln = sh.lines[startIdx + i];
        const int ly = bodyTop + i * lineH;
        const uint32_t pRgb = ln.prefixTone == 0 ? dimRgb : toneColor(ln.prefixTone);
        const uint32_t bRgb = toneColor(ln.bodyTone);

        DrawAtlasText(s, s.canvas, x0 + padX, ly, ln.prefix, pRgb,
                      x0 + padX, ly, x1 - padX, bodyBot);
        const int pLen = static_cast<int>(std::strlen(ln.prefix));
        const int bx = x0 + padX + pLen * s.charW;

        if (ln.barPct >= 0) {
            const int barW = (std::min)(130, (std::max)(40, (x1 - bx - padX) / 2));
            const int barH = (std::max)(6, s.charH - 5);
            const int by = ly + (s.charH - barH) / 2;
            FillRectPremul(f, bx, by, bx + barW, by + barH, PremulARGB(190, 30, 42, 52));
            const int fillW = (barW * ln.barPct) / 100;
            FillRectPremul(f, bx, by, bx + fillW, by + barH,
                           PremulARGB(240, th.brR, th.brG, th.brB));
            const int tx = bx + barW + 8;
            DrawAtlasText(s, s.canvas, tx, ly, ln.body, bRgb,
                          tx, ly, x1 - padX, bodyBot);
            lastLineEndX = tx + static_cast<int>(std::strlen(ln.body)) * s.charW;
        } else {
            DrawAtlasText(s, s.canvas, bx, ly, ln.body, bRgb,
                          bx, ly, x1 - padX, bodyBot);
            lastLineEndX = bx + static_cast<int>(std::strlen(ln.body)) * s.charW;
        }
        lastLineY = ly;
    }

    // Blinking block cursor on the bottom active line
    if ((static_cast<int>(sh.age * 4.5f) & 1) == 0 && lastLineEndX + s.charW + 4 < x1 - padX) {
        FillRectPremul(f, lastLineEndX + 4, lastLineY + 1,
                       lastLineEndX + 4 + s.charW, lastLineY + s.charH - 1,
                       PremulARGB(230, th.hiR, th.hiG, th.hiB));
    }

    // Apply fade envelope to the window rect when popping in/out so alpha remains premultiplied.
    if (env < 0.99f) {
        const uint32_t scale256 = static_cast<uint32_t>(std::clamp(env * 256.0f, 0.0f, 256.0f));
        for (int y = y0; y < y1; ++y) {
            uint32_t* row = f.Row(y);
            for (int x = x0; x < x1; ++x) {
                const uint32_t p = row[x];
                const uint32_t a = ((p >> 24) * scale256) >> 8;
                const uint32_t r = (((p >> 16) & 0xFF) * scale256) >> 8;
                const uint32_t g = (((p >> 8) & 0xFF) * scale256) >> 8;
                const uint32_t b = ((p & 0xFF) * scale256) >> 8;
                row[x] = (a << 24) | (r << 16) | (g << 8) | b;
            }
        }
    }
}

} // namespace

void RenderPopupShells(const Frame& frame, ScreenData* data) {
    if (frame.width <= 0 || frame.height <= 0 || !data) return;

    auto& s = data->GetCustomState<ShellsState>(SHELLS_ID);
    const uint64_t now = NowMs();
    const int targetPx = std::clamp(frame.height / 72, 12, 22);
    if (s.frameW != frame.width || s.frameH != frame.height || s.fontPx != targetPx || s.pool.empty()) {
        s.frameW = frame.width;
        s.frameH = frame.height;
        s.fontPx = targetPx;
        FontSpec spec = TerminalFont(-targetPx);
        spec.quality = FontQuality::Antialiased;
        const FontMetrics fm = MeasureFont(spec);
        s.charW = (std::max)(6, fm.charWidth);
        s.charH = (std::max)(12, fm.height);
        s.atlas.Build(spec, L' ', 95);
        if (s.pool.empty()) {
            s.pool.assign(12, PopupShell{});
        }
        s.lastTick = now;
        s.spawnTimer = 0.0f;
    }

    s.canvas.Begin(frame, 0, 0, frame.width, frame.height);

    const float dt = static_cast<float>((std::min<uint64_t>)(now - s.lastTick, 150)) / 1000.0f;
    s.lastTick = now;

    const int maxShells = std::clamp(g_ShellsCount, 2, 12);
    const float speed = static_cast<float>(std::clamp(g_ShellsSpeed, 0.5, 3.0));

    int activeCount = 0;
    for (int i = 0; i < maxShells; ++i) {
        PopupShell& sh = s.pool[i];
        if (!sh.active) continue;
        sh.age += dt;
        if (sh.age >= sh.life) {
            sh.active = false;
            continue;
        }
        ++activeCount;
        sh.scrollAccum += dt * sh.scrollRate;
        int steps = static_cast<int>(sh.scrollAccum);
        if (steps > 0) {
            sh.scrollAccum -= static_cast<float>(steps);
            steps = (std::min)(steps, 4);
            for (int k = 0; k < steps; ++k) {
                sh.lines.erase(sh.lines.begin());
                ShellLine ln;
                GenerateLine(sh, ln);
                sh.lines.push_back(ln);
            }
        }
        DrawShell(frame, s, sh, g_ShellsColor);
    }

    s.spawnTimer -= dt;
    if (activeCount < maxShells && s.spawnTimer <= 0.0f) {
        for (int i = 0; i < maxShells; ++i) {
            if (!s.pool[i].active) {
                SpawnShell(s.pool[i], frame.width, frame.height, speed);
                DrawShell(frame, s, s.pool[i], g_ShellsColor);
                ++activeCount;
                break;
            }
        }
        s.spawnTimer = (0.18f + static_cast<float>(Rand() % 25) * 0.02f) / speed;
    }

    const bool any = activeCount > 0;
    if (any || s.hadActive) {
        data->dirtyAll = true;
    }
    s.hadActive = any;
}

REGISTER_SCREENSAVER(
    SHELLS_ID,
    L"Pop-up Shells",
    "shells",
    { "shells", "hacker", "term" },
    WRAP_FRAME(RenderPopupShells),
    GetShellsSettings(),
    false,
    true
);
