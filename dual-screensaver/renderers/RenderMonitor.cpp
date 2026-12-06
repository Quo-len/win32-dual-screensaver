#include "framework.h"
#include "ScreensaverRegistry.h"
#include "ScreenData.h"
#include "Settings.h"
#include "PixelCanvas.h"
#include "GlyphAtlas.h"
#include "ColorTheme.h"
#include "../settings/MonitorSettings.h"
#include <winternl.h>
#include <pdh.h>
#include <pdhmsg.h>
#include <dxgi.h>
#include <algorithm>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <string>
#include <unordered_map>
#include <vector>
#include "Clock.h"

#pragma comment(lib, "pdh.lib")

namespace {

constexpr int MONITOR_ID = 41;

typedef NTSTATUS(NTAPI* NtQuerySystemInformationFn)(SYSTEM_INFORMATION_CLASS, PVOID, ULONG, PULONG);

static NtQuerySystemInformationFn GetNtQuery() {
    static NtQuerySystemInformationFn fn = reinterpret_cast<NtQuerySystemInformationFn>(
        GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQuerySystemInformation"));
    return fn;
}

struct ProcessRow {
    std::string name;
    unsigned long pid = 0;
    double cpu = 0.0;
    double memMB = 0.0;
};

struct Readings {
    std::vector<double> cores;  // 0..1
    double total = 0.0;
    double memUsedGB = 0.0, memTotalGB = 0.0;
    bool gpuValid = false;
    double gpuLoad = 0.0;       // 0..1
    double vramUsedGB = 0.0, vramTotalGB = 0.0;
    std::vector<ProcessRow> processes;
};

struct MonitorState {
    // Sampling
    std::vector<SYSTEM_PROCESSOR_PERFORMANCE_INFORMATION> prevCpu;
    std::unordered_map<ULONG_PTR, ULONGLONG> prevProcTime;
    ULONGLONG prevSampleQpc = 0;
    std::vector<unsigned char> procBuffer;
    PDH_HQUERY pdhQuery = NULL;
    PDH_HCOUNTER gpuLoadCounter = NULL;
    PDH_HCOUNTER gpuMemCounter = NULL;
    bool pdhTried = false;
    char gpuName[128] = "GPU";
    double vramTotalGB = 0.0;

    Readings readings;
    std::vector<float> history;
    ULONGLONG lastSampleTick = 0;
    bool hasReadings = false;

    // Drawing
    GlyphAtlas atlas;
    int fontPx = 0;
    int charW = 8;
    int charH = 16;
    PixelCanvas canvas;
    bool drawn = false;
    int drawnW = 0, drawnH = 0;

    ~MonitorState() {
        if (pdhQuery) PdhCloseQuery(pdhQuery);
    }
};

static ULONGLONG QpcNow100ns() {
    LARGE_INTEGER f, c;
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&c);
    return static_cast<ULONGLONG>(c.QuadPart / static_cast<double>(f.QuadPart) * 1e7);
}

static void InitGpu(MonitorState& s) {
    s.pdhTried = true;
    IDXGIFactory1* factory = nullptr;
    if (SUCCEEDED(CreateDXGIFactory1(__uuidof(IDXGIFactory1), reinterpret_cast<void**>(&factory)))) {
        IDXGIAdapter1* adapter = nullptr;
        if (factory->EnumAdapters1(0, &adapter) == S_OK) {
            DXGI_ADAPTER_DESC1 desc = {};
            if (SUCCEEDED(adapter->GetDesc1(&desc))) {
                WideCharToMultiByte(CP_UTF8, 0, desc.Description, -1, s.gpuName, sizeof(s.gpuName), NULL, NULL);
                s.vramTotalGB = desc.DedicatedVideoMemory / (1024.0 * 1024.0 * 1024.0);
            }
            adapter->Release();
        }
        factory->Release();
    }
    if (PdhOpenQueryW(NULL, 0, &s.pdhQuery) != ERROR_SUCCESS) {
        s.pdhQuery = NULL;
        return;
    }
    if (PdhAddEnglishCounterW(s.pdhQuery, L"\\GPU Engine(*engtype_3D)\\Utilization Percentage", 0, &s.gpuLoadCounter) != ERROR_SUCCESS) {
        s.gpuLoadCounter = NULL;
    }
    if (PdhAddEnglishCounterW(s.pdhQuery, L"\\GPU Adapter Memory(*)\\Dedicated Usage", 0, &s.gpuMemCounter) != ERROR_SUCCESS) {
        s.gpuMemCounter = NULL;
    }
    PdhCollectQueryData(s.pdhQuery);
}

// Sum of every instance of a wildcard counter.
static bool SumCounter(PDH_HCOUNTER counter, double& sum) {
    DWORD bytes = 0, count = 0;
    if (PdhGetFormattedCounterArrayW(counter, PDH_FMT_DOUBLE, &bytes, &count, NULL) != PDH_MORE_DATA) return false;
    std::vector<unsigned char> buf(bytes);
    auto* items = reinterpret_cast<PDH_FMT_COUNTERVALUE_ITEM_W*>(buf.data());
    if (PdhGetFormattedCounterArrayW(counter, PDH_FMT_DOUBLE, &bytes, &count, items) != ERROR_SUCCESS) return false;
    sum = 0.0;
    for (DWORD i = 0; i < count; ++i) {
        if (items[i].FmtValue.CStatus == PDH_CSTATUS_VALID_DATA || items[i].FmtValue.CStatus == PDH_CSTATUS_NEW_DATA) {
            sum += items[i].FmtValue.doubleValue;
        }
    }
    return true;
}

static void Sample(MonitorState& s) {
    Readings r;
    NtQuerySystemInformationFn query = GetNtQuery();
    const ULONGLONG nowQpc = QpcNow100ns();
    const double elapsed100ns = s.prevSampleQpc ? static_cast<double>(nowQpc - s.prevSampleQpc) : 0.0;

    // Per-core CPU
    SYSTEM_INFO si;
    GetSystemInfo(&si);
    const int cores = (std::max)(1, static_cast<int>(si.dwNumberOfProcessors));
    std::vector<SYSTEM_PROCESSOR_PERFORMANCE_INFORMATION> cpu(cores);
    if (query && query(SystemProcessorPerformanceInformation, cpu.data(), static_cast<ULONG>(cpu.size() * sizeof(cpu[0])), NULL) >= 0) {
        if (s.prevCpu.size() == cpu.size()) {
            double sum = 0.0;
            for (int i = 0; i < cores; ++i) {
                const double idle = static_cast<double>(cpu[i].IdleTime.QuadPart - s.prevCpu[i].IdleTime.QuadPart);
                const double busy = static_cast<double>((cpu[i].KernelTime.QuadPart - s.prevCpu[i].KernelTime.QuadPart) +
                                                        (cpu[i].UserTime.QuadPart - s.prevCpu[i].UserTime.QuadPart));
                const double use = busy > 0.0 ? std::clamp(1.0 - idle / busy, 0.0, 1.0) : 0.0;
                r.cores.push_back(use);
                sum += use;
            }
            r.total = sum / cores;
        } else {
            r.cores.assign(cores, 0.0);
        }
        s.prevCpu = cpu;
    }

    // Memory
    MEMORYSTATUSEX ms = { sizeof(ms) };
    if (GlobalMemoryStatusEx(&ms)) {
        r.memTotalGB = ms.ullTotalPhys / (1024.0 * 1024.0 * 1024.0);
        r.memUsedGB = (ms.ullTotalPhys - ms.ullAvailPhys) / (1024.0 * 1024.0 * 1024.0);
    }

    // GPU
    if (g_MonitorShowGpu) {
        if (!s.pdhTried) InitGpu(s);
        if (s.pdhQuery && PdhCollectQueryData(s.pdhQuery) == ERROR_SUCCESS) {
            double load = 0.0, mem = 0.0;
            if (s.gpuLoadCounter && SumCounter(s.gpuLoadCounter, load)) {
                r.gpuValid = true;
                r.gpuLoad = std::clamp(load / 100.0, 0.0, 1.0);
            }
            if (s.gpuMemCounter && SumCounter(s.gpuMemCounter, mem)) {
                r.vramUsedGB = mem / (1024.0 * 1024.0 * 1024.0);
            }
        }
        r.vramTotalGB = s.vramTotalGB;
    }

    // Processes, all in one call
    if (g_MonitorShowProcesses && query) {
        ULONG needed = 0;
        if (s.procBuffer.empty()) s.procBuffer.resize(512 * 1024);
        NTSTATUS st;
        while ((st = query(SystemProcessInformation, s.procBuffer.data(), static_cast<ULONG>(s.procBuffer.size()), &needed)) == static_cast<NTSTATUS>(0xC0000004L)) {
            s.procBuffer.resize((std::max)(static_cast<size_t>(needed) + 64 * 1024, s.procBuffer.size() * 2));
        }
        if (st >= 0) {
            std::unordered_map<ULONG_PTR, ULONGLONG> seen;
            size_t offset = 0;
            for (;;) {
                const auto* p = reinterpret_cast<const SYSTEM_PROCESS_INFORMATION*>(s.procBuffer.data() + offset);
                const ULONG_PTR pid = reinterpret_cast<ULONG_PTR>(p->UniqueProcessId);
                // UserTime and KernelTime sit at bytes 32 and 40 of the reserved block.
                LARGE_INTEGER user, kernel;
                memcpy(&user, p->Reserved1 + 32, sizeof(user));
                memcpy(&kernel, p->Reserved1 + 40, sizeof(kernel));
                const ULONGLONG time = static_cast<ULONGLONG>(user.QuadPart + kernel.QuadPart);
                seen[pid] = time;
                if (pid != 0) {
                    ProcessRow row;
                    row.pid = static_cast<unsigned long>(pid);
                    for (USHORT i = 0; p->ImageName.Buffer && i < p->ImageName.Length / sizeof(WCHAR); ++i) {
                        const WCHAR c = p->ImageName.Buffer[i];
                        row.name += (c >= 32 && c < 127) ? static_cast<char>(c) : '?';
                    }
                    if (row.name.empty()) row.name = "System";
                    auto prev = s.prevProcTime.find(pid);
                    if (prev != s.prevProcTime.end() && elapsed100ns > 0.0 && time >= prev->second) {
                        row.cpu = static_cast<double>(time - prev->second) / (elapsed100ns * cores) * 100.0;
                    }
                    row.memMB = p->WorkingSetSize / (1024.0 * 1024.0);
                    r.processes.push_back(row);
                }
                if (p->NextEntryOffset == 0) break;
                offset += p->NextEntryOffset;
            }
            s.prevProcTime.swap(seen);
            std::sort(r.processes.begin(), r.processes.end(), [](const ProcessRow& a, const ProcessRow& b) {
                return a.cpu != b.cpu ? a.cpu > b.cpu : a.memMB > b.memMB;
            });
            if (r.processes.size() > 15) r.processes.resize(15);
        }
    }

    s.prevSampleQpc = nowQpc;
    s.readings = r;
    s.history.push_back(static_cast<float>(r.total));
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
    const Readings& r = s.readings;
    const int cols = width / s.charW;
    const int rows = height / s.charH;
    const int margin = 2;
    const int usable = cols - margin * 2;
    int row = 1;

    // Title line with uptime and clock
    SYSTEMTIME st;
    GetLocalTime(&st);
    const ULONGLONG up = NowMs() / 1000;
    Text(s, margin, row, "DUALSAVER SYSTEM MONITOR", c.title);
    const std::string right = Format("up %llud %02llu:%02llu:%02llu   %02d:%02d:%02d", up / 86400, (up / 3600) % 24, (up / 60) % 60, up % 60,
        st.wHour, st.wMinute, st.wSecond);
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
        Text(s, margin + 6, row++, s.gpuName, c.dim);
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
            const ProcessRow& p = r.processes[i];
            std::string name = p.name.substr(0, static_cast<size_t>(nameW));
            Text(s, margin, row, Format("%7lu  %-*s %6.1f%% %7.0f MB", p.pid, nameW, name.c_str(), p.cpu, p.memMB),
                p.cpu >= 10.0 ? c.mid : c.text);
        }
    }
}

} // namespace

void RenderMonitor(HDC memDC, ScreenData* data, int width, int height, const RECT& rect) {
    if (width <= 0 || height <= 0) return;
    auto& s = data->GetCustomState<MonitorState>(MONITOR_ID);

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
        s.drawn = false;
    }

    // Readings change only once per refresh; between refreshes the screen is left untouched.
    const ULONGLONG now = NowMs();
    const bool refresh = !s.hasReadings || now - s.lastSampleTick >= static_cast<ULONGLONG>(std::clamp(g_MonitorRefresh, 250, 2000));
    if (refresh) {
        const bool first = !s.hasReadings;
        Sample(s);
        // Usage needs two samples; take the second one a quarter second after the first.
        s.lastSampleTick = first ? now - static_cast<ULONGLONG>(std::clamp(g_MonitorRefresh, 250, 2000)) + 250 : now;
    }

    s.canvas.Begin(memDC, rect.left, rect.top, width, height);
    const bool redraw = refresh || data->fullRedraw || !s.drawn || s.drawnW != width || s.drawnH != height || !s.canvas.IsDirect();
    if (redraw) {
        s.canvas.Clear(0x000000);
        Draw(s, width, height);
        s.drawn = true;
        s.drawnW = width;
        s.drawnH = height;
    } else {
        data->MarkClean();
    }
    s.canvas.End(memDC);
}

REGISTER_SCREENSAVER(
    MONITOR_ID,
    L"System Monitor",
    "monitor",
    { "monitor", "top", "sysmon" },
    WRAP_LEGACY(RenderMonitor),
    GetMonitorSettings(),
    true
);
