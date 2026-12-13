#include "ScreensaverRegistry.h"
#include "ScreenData.h"
#include "../settings/ClockSettings.h"
#include "PixelCanvas.h"
#include "GlyphAtlas.h"
#include "ColorTheme.h"
#include "../settings/MonitorSettings.h"
#include "SysInfo.h"
#include <algorithm>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>
#include "Clock.h"


namespace {

constexpr int MONITOR_ID = 41;

struct MonitorState {
    SysSampler sampler;
    SysReadings readings;
    std::vector<float> history;
    uint64_t lastSampleTick = 0;
    bool hasReadings = false;

    // Drawing
    GlyphAtlas atlas;
    int fontPx = 0;
    int charW = 8;
    int charH = 16;
    PixelCanvas canvas;
    bool drawn = false;
    int drawnW = 0, drawnH = 0;
};

static void Sample(MonitorState& s) {
    s.readings = s.sampler.Sample(g_MonitorShowGpu, g_MonitorShowProcesses);
    s.history.push_back(static_cast<float>(s.readings.total));
    const size_t maxSamples = static_cast<size_t>((std::max)(2, std::clamp(g_MonitorHistory, 30, 300) * 1000 / std::clamp(g_MonitorRefresh, 250, 2000)));
    while (s.history.size() > maxSamples) s.history.erase(s.history.begin());
    s.hasReadings = true;
}

// ---------------------------------------------------------------- drawing

struct Colors {
    uint32_t title, text, dim, low, mid, high, graph, frame;
};

static Colors MakeColors() {
    Colors c = { 0xFFCD32, 0xAAB9CD, 0x50596B, 0x50E678, 0xFFC83C, 0xFF5A5A, 0x5AC8FF, 0x283246 };
    if (g_MonitorTheme != COLOR_THEME_DEFAULT) {
        const uint32_t base = GetColorThemeBase(g_MonitorTheme, 0xFFFFFF);
        const uint32_t hi = GetColorThemeHighlight(g_MonitorTheme, 0xFFFFFF);
        c.title = hi;
        c.low = ScaleRgb(base, 170);
        c.mid = ScaleRgb(base, 220);
        c.high = base;
        c.graph = base;
    }
    return c;
}

static void Text(MonitorState& s, int col, int row, const std::string& text, uint32_t rgb) {
    for (size_t i = 0; i < text.size(); ++i) {
        const char ch = text[i];
        if (ch > ' ' && ch < 127) s.atlas.Draw(s.canvas, (col + static_cast<int>(i)) * s.charW, row * s.charH, ch - ' ', rgb);
    }
}

static std::string Format(const char* fmt, ...) {
    char buf[256];
    va_list args;
    va_start(args, fmt);
    vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);
    return buf;
}

// htop-style meter: "LABEL[|||||||      ]  42.0%"
static void Meter(MonitorState& s, const Colors& c, int col, int row, int width, const std::string& label, double value, const std::string& suffix) {
    Text(s, col, row, label, c.text);
    const int barStart = col + static_cast<int>(label.size());
    const int inner = (std::max)(4, width - static_cast<int>(label.size()) - static_cast<int>(suffix.size()) - 2);
    Text(s, barStart, row, "[", c.dim);
    const int filled = static_cast<int>(std::clamp(value, 0.0, 1.0) * inner + 0.5);
    for (int i = 0; i < filled; ++i) {
        const double at = static_cast<double>(i) / inner;
        const uint32_t col2 = at < 0.5 ? c.low : (at < 0.8 ? c.mid : c.high);
        s.atlas.Draw(s.canvas, (barStart + 1 + i) * s.charW, row * s.charH, '|' - ' ', col2);
    }
    Text(s, barStart + inner + 1, row, "]", c.dim);
    Text(s, barStart + inner + 2, row, suffix, c.text);
}

static void Draw(MonitorState& s, int width, int height) {
    const Colors c = MakeColors();
    const SysReadings& r = s.readings;
    const int cols = width / s.charW;
    const int rows = height / s.charH;
    const int margin = 2;
    const int usable = cols - margin * 2;
    int row = 1;

    // Title line with uptime and clock
    const LocalTime st = NowLocal();
    const uint64_t up = NowMs() / 1000;
    Text(s, margin, row, "DUALSAVER SYSTEM MONITOR", c.title);
    const std::string right = Format("up %llud %02llu:%02llu:%02llu   %02d:%02d:%02d", up / 86400, (up / 3600) % 24, (up / 60) % 60, up % 60,
        st.hour, st.minute, st.second);
    Text(s, cols - margin - static_cast<int>(right.size()), row, right, c.text);
    row += 2;

    if (g_MonitorShowCores && !r.cores.empty()) {
        const int perRow = usable >= 110 ? 2 : 1;
        const int colW = usable / perRow - (perRow > 1 ? 2 : 0);
        for (size_t i = 0; i < r.cores.size(); ++i) {
            const int x = margin + static_cast<int>(i % perRow) * (colW + 4);
            Meter(s, c, x, row, colW, Format("CPU%-3zu", i), r.cores[i], Format("%5.1f%%", r.cores[i] * 100.0));
            if (i % perRow == static_cast<size_t>(perRow - 1) || i + 1 == r.cores.size()) ++row;
        }
        ++row;
    }
    if (g_MonitorShowMemory) {
        Meter(s, c, margin, row++, usable, "MEM   ", r.memTotalGB > 0 ? r.memUsedGB / r.memTotalGB : 0.0,
            Format("%5.1f / %.1f GB", r.memUsedGB, r.memTotalGB));
    }
    if (g_MonitorShowGpu && r.gpuValid) {
        Meter(s, c, margin, row++, usable, "GPU   ", r.gpuLoad, Format("%5.1f%%", r.gpuLoad * 100.0));
        if (r.vramTotalGB > 0.0) {
            Meter(s, c, margin, row++, usable, "VRAM  ", r.vramUsedGB / r.vramTotalGB, Format("%5.1f / %.1f GB", r.vramUsedGB, r.vramTotalGB));
        }
        Text(s, margin + 6, row++, s.sampler.GpuName(), c.dim);
    }
    if (g_MonitorShowMemory || (g_MonitorShowGpu && r.gpuValid)) ++row;

    const int procRows = g_MonitorShowProcesses ? std::clamp(g_MonitorTopProcesses, 3, 15) + 2 : 0;
    const int graphRows = g_MonitorShowGraph ? rows - row - procRows - 2 : 0;

    if (graphRows >= 4) {
        Text(s, margin, row, Format("CPU HISTORY  %ds", std::clamp(g_MonitorHistory, 30, 300)), c.text);
        ++row;
        const int gx = (margin + 5) * s.charW;
        const int gy = (row + 1) * s.charH;
        const int gw = (usable - 5) * s.charW;
        const int gh = (graphRows - 2) * s.charH;
        for (int k = 0; k <= 4; ++k) {
            const int y = gy + gh - gh * k / 4;
            s.canvas.FillRect(gx, y, gw, 1, c.frame);
            Text(s, margin, (y - s.charH / 2) / s.charH, Format("%3d%%", k * 25), c.dim);
        }
        const size_t maxSamples = static_cast<size_t>((std::max)(2, std::clamp(g_MonitorHistory, 30, 300) * 1000 / std::clamp(g_MonitorRefresh, 250, 2000)));
        const float step = static_cast<float>(gw) / static_cast<float>(maxSamples);
        const size_t n = s.history.size();
        for (size_t i = 0; i < n; ++i) {
            const int x0 = gx + gw - static_cast<int>((n - i) * step);
            const int x1 = gx + gw - static_cast<int>((n - i - 1) * step);
            const int h = static_cast<int>(s.history[i] * gh);
            s.canvas.FillRect(x0, gy + gh - h, (std::max)(1, x1 - x0 - 1), h, ScaleRgb(c.graph, 150));
            s.canvas.FillRect(x0, gy + gh - h, (std::max)(1, x1 - x0 - 1), 2, c.graph);
        }
        row += graphRows;
    }

    if (g_MonitorShowProcesses && row + 2 < rows) {
        const int nameW = (std::max)(16, (std::min)(40, usable - 34));
        Text(s, margin, row, Format("%7s  %-*s %7s %10s", "PID", nameW, "NAME", "CPU%", "MEM"), c.title);
        ++row;
        const int count = (std::min)(static_cast<int>(r.processes.size()), std::clamp(g_MonitorTopProcesses, 3, 15));
        for (int i = 0; i < count && row < rows; ++i, ++row) {
            const SysProcess& p = r.processes[i];
            std::string name = p.name.substr(0, static_cast<size_t>(nameW));
            Text(s, margin, row, Format("%7lu  %-*s %6.1f%% %7.0f MB", p.pid, nameW, name.c_str(), p.cpu, p.memMB),
                p.cpu >= 10.0 ? c.mid : c.text);
        }
    }
}

} // namespace

void RenderMonitor(const Frame& frame, ScreenData* data) {
    const int width = frame.width;
    const int height = frame.height;
    if (width <= 0 || height <= 0) return;
    auto& s = data->GetCustomState<MonitorState>(MONITOR_ID);

    const int fontPx = data->isPreview ? 9 : (std::max)(10, g_TextSize - 2);
    if (s.fontPx != fontPx) {
        FontSpec font = TerminalFont(fontPx);
        font.quality = FontQuality::ClearType;
        const FontMetrics fm = MeasureFont(font);
        s.charW = (std::max)(4, fm.charWidth);
        s.charH = (std::max)(8, fm.height);
        s.atlas.Build(font, L' ', 95);
        s.fontPx = fontPx;
        s.drawn = false;
    }

    // Readings change only once per refresh; between refreshes the screen is left untouched.
    const uint64_t now = NowMs();
    const bool refresh = !s.hasReadings || now - s.lastSampleTick >= static_cast<uint64_t>(std::clamp(g_MonitorRefresh, 250, 2000));
    if (refresh) {
        const bool first = !s.hasReadings;
        Sample(s);
        // Usage needs two samples; take the second one a quarter second after the first.
        s.lastSampleTick = first ? now - static_cast<uint64_t>(std::clamp(g_MonitorRefresh, 250, 2000)) + 250 : now;
    }

    s.canvas.Begin(frame, 0, 0, width, height);
    const bool redraw = refresh || data->fullRedraw || !s.drawn || s.drawnW != width || s.drawnH != height;
    if (redraw) {
        s.canvas.Clear(0x000000);
        Draw(s, width, height);
        s.drawn = true;
        s.drawnW = width;
        s.drawnH = height;
    } else {
        data->MarkClean();
    }
}

REGISTER_SCREENSAVER(
    MONITOR_ID,
    L"System Monitor",
    "monitor",
    { "monitor", "top", "sysmon" },
    WRAP_FRAME(RenderMonitor),
    GetMonitorSettings(),
    true
);
