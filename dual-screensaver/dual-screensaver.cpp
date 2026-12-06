#include "framework.h"
#include "dual-screensaver.h"
#include "ConfigUI.h"
#include "Settings.h"
#include "ScreenData.h"
#include "Benchmark.h"
#include "utils/SystemMetrics.h"
#include "utils/PixelCanvas.h"
#include "utils/BackBuffer.h"
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <vector>
#include <algorithm>
#include <psapi.h>
#include <combaseapi.h>
#include <dxgi.h>
#include <dxgi1_4.h>
#include <shellapi.h>
#pragma comment(lib, "shell32.lib")
#include "Random.h"
#include "Clock.h"

#pragma comment(lib, "psapi.lib")
#pragma comment(lib, "dxgi.lib")

#define MAX_LOADSTRING 100

HINSTANCE hInst;
WCHAR szTitle[MAX_LOADSTRING] = L"DualSaver";
WCHAR szWindowClass[MAX_LOADSTRING] = L"DualSaverClass";

bool g_ShowDebugHUD = false;
bool g_Force4K = false;
static std::vector<HWND> g_MonitorWindows;
static bool g_DisplayChangePending = false;
static bool g_ReconcilingMonitors = false;

struct MonitorDesc {
	RECT rect;
	bool isPrimary;
};

static BOOL CALLBACK ReconcileEnumProc(HMONITOR hMonitor, HDC, LPRECT, LPARAM lParam)
{
	auto* list = reinterpret_cast<std::vector<MonitorDesc>*>(lParam);
	MONITORINFO mi = { sizeof(mi) };
	if (GetMonitorInfo(hMonitor, &mi)) {
		list->push_back({ mi.rcMonitor, (mi.dwFlags & MONITORINFOF_PRIMARY) != 0 });
	}
	return TRUE;
}

static void ReconcileMonitorWindows()
{
	if (g_Force4K) return;

	std::vector<MonitorDesc> monitors;
	EnumDisplayMonitors(NULL, NULL, ReconcileEnumProc, reinterpret_cast<LPARAM>(&monitors));
	if (monitors.empty()) return;

	g_MonitorWindows.erase(
		std::remove_if(g_MonitorWindows.begin(), g_MonitorWindows.end(),
			[](HWND hwnd) { return !IsWindow(hwnd); }),
		g_MonitorWindows.end());

	const size_t shared = (std::min)(g_MonitorWindows.size(), monitors.size());
	for (size_t i = 0; i < shared; ++i) {
		HWND hwnd = g_MonitorWindows[i];
		ScreenData* sd = (ScreenData*)GetWindowLongPtr(hwnd, GWLP_USERDATA);
		if (sd) sd->isPrimary = monitors[i].isPrimary;
		const RECT& r = monitors[i].rect;
		SetWindowPos(hwnd, HWND_TOPMOST, r.left, r.top, r.right - r.left, r.bottom - r.top,
			SWP_NOACTIVATE | SWP_SHOWWINDOW);
		InvalidateRect(hwnd, NULL, FALSE);
	}

	if (g_MonitorWindows.size() > monitors.size()) {
		g_ReconcilingMonitors = true;
		while (g_MonitorWindows.size() > monitors.size()) {
			HWND extra = g_MonitorWindows.back();
			g_MonitorWindows.pop_back();
			DestroyWindow(extra);
		}
		g_ReconcilingMonitors = false;
	}

	for (size_t i = g_MonitorWindows.size(); i < monitors.size(); ++i) {
		const RECT& r = monitors[i].rect;
		HWND hwnd = CreateWindowExW(WS_EX_TOPMOST, szWindowClass, szTitle,
			WS_POPUP | WS_VISIBLE,
			r.left, r.top, r.right - r.left, r.bottom - r.top,
			nullptr, nullptr, hInst, (LPVOID)(UINT_PTR)monitors[i].isPrimary);
		if (hwnd) g_MonitorWindows.push_back(hwnd);
	}
}

#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002
#endif

static LONGLONG GetQpf()
{
	static LONGLONG s_qpf = []() {
		LARGE_INTEGER f;
		QueryPerformanceFrequency(&f);
		return f.QuadPart > 0 ? f.QuadPart : 1;
	}();
	return s_qpf;
}


ATOM                MyRegisterClass(HINSTANCE hInstance);
BOOL                InitInstance(HINSTANCE, int);
LRESULT CALLBACK    WndProc(HWND, UINT, WPARAM, LPARAM);
BOOL CALLBACK       MonitorEnumProc(HMONITOR, HDC, LPRECT, LPARAM);
static void         RenderFrames(const std::vector<HWND>& windows);



int APIENTRY wWinMain(_In_ HINSTANCE hInstance, _In_opt_ HINSTANCE hPrevInstance, _In_ LPWSTR lpCmdLine, _In_ int nCmdShow)
{
	hInst = hInstance;
	SeedRand((unsigned int)time(NULL));
	LoadSettings();

	if (wcsstr(lpCmdLine, L"--golden"))
	{
		int argc = 0;
		LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
		std::wstring file = L"golden.txt";
		bool update = false;
		for (int i = 1; i < argc; ++i) {
			if (wcscmp(argv[i], L"--golden") == 0 && i + 1 < argc && argv[i + 1][0] != L'-') file = argv[++i];
			else if (wcscmp(argv[i], L"--update") == 0) update = true;
		}
		LocalFree(argv);
		return RunGolden(file, update);
	}

	if (wcsstr(lpCmdLine, L"/benchmark") || wcsstr(lpCmdLine, L"--benchmark") || wcsstr(lpCmdLine, L"/bench") || wcsstr(lpCmdLine, L"-bench"))
	{
		int width = 1920;
		int height = 1080;
		if (wcsstr(lpCmdLine, L"4k") || wcsstr(lpCmdLine, L"4K") || wcsstr(lpCmdLine, L"2160") || wcsstr(lpCmdLine, L"3840"))
		{
			width = 3840;
			height = 2160;
		}
		else if (wcsstr(lpCmdLine, L"720") || wcsstr(lpCmdLine, L"720p"))
		{
			width = 1280;
			height = 720;
		}
		bool visual = (wcsstr(lpCmdLine, L"visual") != NULL || wcsstr(lpCmdLine, L"show") != NULL || wcsstr(lpCmdLine, L"gui") != NULL || wcsstr(lpCmdLine, L"window") != NULL);
		return RunBenchmark(width, height, 25, 75, visual);
	}
	if (wcsstr(lpCmdLine, L"/debug") || wcsstr(lpCmdLine, L"--debug") || wcsstr(lpCmdLine, L"-debug"))
	{
		g_ShowDebugHUD = true;
	}
	if (wcsstr(lpCmdLine, L"/4k") || wcsstr(lpCmdLine, L"--4k") || wcsstr(lpCmdLine, L"-4k") || wcsstr(lpCmdLine, L" 4k"))
	{
		g_Force4K = true;
	}

	WCHAR* cmdCopy = _wcsdup(lpCmdLine);
	WCHAR* context = NULL;
	WCHAR* token = wcstok_s(cmdCopy, L" \t", &context);
	WCHAR* foundArgs[2] = { NULL, NULL };
	int foundCount = 0;
	while (token && foundCount < 2) {
		if (token[0] != L'/' && token[0] != L'-') {
			foundArgs[foundCount++] = token;
		}
		token = wcstok_s(NULL, L" \t", &context);
	}
	if (foundCount == 1 || foundCount == 2) {
		int found1 = -1, found2 = -1;
		if (foundArgs[0]) {
			const auto* def1 = ScreensaverRegistry::FindByAlias(foundArgs[0]);
			if (def1) found1 = def1->id;
		}
		if (foundCount == 2 && foundArgs[1]) {
			const auto* def2 = ScreensaverRegistry::FindByAlias(foundArgs[1]);
			if (def2) found2 = def2->id;
		}
		if (found1 >= 0 && foundCount == 1) {
			g_ModePrimary = found1;
			g_ModeSecondary = found1;
			g_RandomMode = 0;
		}
		else if (found1 >= 0 && found2 >= 0 && foundCount == 2) {
			g_ModePrimary = found1;
			g_ModeSecondary = found2;
			g_RandomMode = 0;
		}
	}
	free(cmdCopy);

	if (wcsstr(lpCmdLine, L"/pool") || wcsstr(lpCmdLine, L"/POOL") || wcsstr(lpCmdLine, L"/c") || wcsstr(lpCmdLine, L"/C"))
	{
		ShowSettingsWindow(hInstance);
		return 0;
	}

	if (g_RandomMode) {
		std::vector<int> pool;
		int numScreensavers = ScreensaverRegistry::GetCount();
		for (int i = 0; i < numScreensavers; ++i) {
			if (g_RandomPool & (1ULL << i)) {
				pool.push_back(i);
			}
		}
		if (pool.empty()) {
			for (int i = 0; i < numScreensavers; ++i) pool.push_back(i);
		}
		g_ModePrimary = pool[Rand() % pool.size()];
		g_ModeSecondary = pool[Rand() % pool.size()];
	}

	LoadStringW(hInstance, IDS_APP_TITLE, szTitle, MAX_LOADSTRING);
	LoadStringW(hInstance, IDC_DUALSCREENSAVER, szWindowClass, MAX_LOADSTRING);
	MyRegisterClass(hInstance);

	if (wcsstr(lpCmdLine, L"/p") || wcsstr(lpCmdLine, L"/P"))
	{
		WCHAR* spacePos = wcschr(lpCmdLine, L' ');
		if (spacePos)
		{
			HWND hParent = (HWND)_wcstoui64(spacePos + 1, NULL, 10);
			RECT rc;
			GetClientRect(hParent, &rc);
			CreateWindowExW(0, szWindowClass, szTitle, WS_CHILD | WS_VISIBLE,
				0, 0, rc.right, rc.bottom, hParent, NULL, hInstance, (LPVOID)TRUE);

			MSG msg;
			while (GetMessage(&msg, nullptr, 0, 0))
			{
				TranslateMessage(&msg);
				DispatchMessage(&msg);
			}
		}
		return 0;
	}

	if (!InitInstance(hInstance, nCmdShow)) return FALSE;

	HANDLE hTimer = CreateWaitableTimerExW(NULL, NULL, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
	if (!hTimer) {
		hTimer = CreateWaitableTimerW(NULL, FALSE, NULL);
	}

	const LONGLONG qpf = GetQpf();
	const LONGLONG frameTicks = qpf / 30;
	LARGE_INTEGER qpcNow;
	QueryPerformanceCounter(&qpcNow);
	LONGLONG nextTickQpc = qpcNow.QuadPart + frameTicks;

	MSG msg = {};
	bool running = true;
	while (running)
	{
		while (PeekMessage(&msg, nullptr, 0, 0, PM_REMOVE))
		{
			if (msg.message == WM_QUIT) {
				running = false;
				break;
			}
			TranslateMessage(&msg);
			DispatchMessage(&msg);
		}
		if (!running) break;

		if (g_DisplayChangePending) {
			g_DisplayChangePending = false;
			ReconcileMonitorWindows();
		}

		QueryPerformanceCounter(&qpcNow);
		if (qpcNow.QuadPart >= nextTickQpc) {
			if (qpcNow.QuadPart - nextTickQpc > frameTicks * 3) {
				nextTickQpc = qpcNow.QuadPart + frameTicks;
			} else {
				nextTickQpc += frameTicks;
			}
			RenderFrames(g_MonitorWindows);
		}

		QueryPerformanceCounter(&qpcNow);
		LONGLONG remainingQpc = nextTickQpc - qpcNow.QuadPart;
		if (remainingQpc > 0 && hTimer) {
			LONGLONG wait100ns = (remainingQpc * 10000000LL) / qpf;
			if (wait100ns < 1000) wait100ns = 1000;
			LARGE_INTEGER dueTime;
			dueTime.QuadPart = -wait100ns;
			SetWaitableTimer(hTimer, &dueTime, 0, NULL, NULL, FALSE);
			MsgWaitForMultipleObjects(1, &hTimer, FALSE, INFINITE, QS_ALLINPUT);
		} else if (!hTimer) {
			Sleep(1);
		}
	}

	if (hTimer) CloseHandle(hTimer);
	return (int)msg.wParam;
}

ATOM MyRegisterClass(HINSTANCE hInstance)
{
	WNDCLASSEXW wcex = { sizeof(WNDCLASSEX) };
	wcex.style = CS_HREDRAW | CS_VREDRAW;
	wcex.lpfnWndProc = WndProc;
	wcex.hInstance = hInstance;
	wcex.hIcon = LoadIcon(hInstance, MAKEINTRESOURCE(IDI_DUALSCREENSAVER));
	wcex.hCursor = LoadCursor(nullptr, IDC_ARROW);
	wcex.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
	wcex.lpszClassName = szWindowClass;
	wcex.hIconSm = LoadIcon(wcex.hInstance, MAKEINTRESOURCE(IDI_SMALL));
	return RegisterClassExW(&wcex);
}

BOOL InitInstance(HINSTANCE hInstance, int nCmdShow)
{
	hInst = hInstance;
	if (g_Force4K)
	{
		HWND hwnd = CreateWindowExW(WS_EX_TOPMOST, szWindowClass, szTitle,
			WS_POPUP | WS_VISIBLE,
			0, 0, 3840, 2160,
			nullptr, nullptr, hInst, (LPVOID)(UINT_PTR)1);
		if (hwnd) g_MonitorWindows.push_back(hwnd);
		ShowCursor(FALSE);
		return TRUE;
	}
	EnumDisplayMonitors(NULL, NULL, MonitorEnumProc, 0);
	return TRUE;
}

BOOL CALLBACK MonitorEnumProc(HMONITOR hMonitor, HDC hdcMonitor, LPRECT lprcMonitor, LPARAM dwData)
{
	MONITORINFO mi = { sizeof(mi) };
	GetMonitorInfo(hMonitor, &mi);

	HWND hwnd = CreateWindowExW(WS_EX_TOPMOST, szWindowClass, szTitle,
		WS_POPUP | WS_VISIBLE,
		mi.rcMonitor.left, mi.rcMonitor.top,
		mi.rcMonitor.right - mi.rcMonitor.left,
		mi.rcMonitor.bottom - mi.rcMonitor.top,
		nullptr, nullptr, hInst, (LPVOID)(UINT_PTR)(mi.dwFlags & MONITORINFOF_PRIMARY));
	if (hwnd) g_MonitorWindows.push_back(hwnd);

	ShowCursor(FALSE);
	return TRUE;
}


static void DrawDebugHUD(HDC hdc, ScreenData* data, int width, int height, int mode)
{
	int boxW = 310;
	int boxH = 158;
	int boxX = width - boxW - 20;
	int boxY = 20;

	// Background card (cached GDI objects)
	if (!data->hudBgBrush) data->hudBgBrush = CreateSolidBrush(RGB(15, 20, 28));
	if (!data->hudBorderPen) data->hudBorderPen = CreatePen(PS_SOLID, 1, RGB(55, 75, 110));
	if (!data->hudFont) {
		data->hudFont = CreateFontA(14, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
			OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY,
			FIXED_PITCH | FF_MODERN, "Consolas");
	}
	HGDIOBJ oldBrush = SelectObject(hdc, data->hudBgBrush);
	HGDIOBJ oldPen = SelectObject(hdc, data->hudBorderPen);

	RoundRect(hdc, boxX, boxY, boxX + boxW, boxY + boxH, 8, 8);

	SelectObject(hdc, oldBrush);
	SelectObject(hdc, oldPen);

	// Font & text setup
	HGDIOBJ oldFont = SelectObject(hdc, data->hudFont);
	SetBkMode(hdc, TRANSPARENT);

	// Line 1: Title
	SetTextColor(hdc, RGB(255, 205, 50));
	TextOutA(hdc, boxX + 12, boxY + 10, "[F5] PERFORMANCE HUD", 20);

	// Metrics
	ProcessMetrics pm = SystemMetrics::GetCurrentMetrics();
	double ramMB = pm.ramMB;
	double cpuPercent = pm.cpuPercent;
	double vramMB = pm.vramMB;
	DWORD gdiHandles = pm.gdiHandles;

	char buf[128];

	// Line 2: Mode name
	SetTextColor(hdc, RGB(220, 230, 245));
	char modeNameA[64];
	WideCharToMultiByte(CP_UTF8, 0, g_modeNames[mode], -1, modeNameA, sizeof(modeNameA), NULL, NULL);
	int len = sprintf_s(buf, "Mode: %s (#%02d)", modeNameA, mode);
	TextOutA(hdc, boxX + 12, boxY + 30, buf, len);

	// Line 3: Render time
	double lastMs = data->lastRenderTimeMs;
	double avgMs = data->avgRenderTimeMs;
	COLORREF perfColor = (avgMs > 16.67) ? RGB(255, 90, 90) : (avgMs > 8.0 ? RGB(255, 180, 50) : RGB(80, 230, 120));
	SetTextColor(hdc, perfColor);
	len = sprintf_s(buf, "Render: %.2f ms (Avg: %.2f ms)", lastMs, avgMs);
	TextOutA(hdc, boxX + 12, boxY + 50, buf, len);

	// Line 4: FPS
	double maxFps = (avgMs > 0.001) ? (1000.0 / avgMs) : 9999.0;
	SetTextColor(hdc, RGB(180, 200, 220));
	len = sprintf_s(buf, "FPS: %.0f / 30 (Max: %.0f)", data->currentFps, maxFps);
	TextOutA(hdc, boxX + 12, boxY + 70, buf, len);

	// Line 5: CPU & RAM
	SetTextColor(hdc, RGB(130, 210, 255));
	len = sprintf_s(buf, "CPU: %.1f%% | RAM: %.1f MB", cpuPercent, ramMB);
	TextOutA(hdc, boxX + 12, boxY + 90, buf, len);

	// Line 6: GPU & VRAM
	SetTextColor(hdc, RGB(180, 160, 255));
	len = sprintf_s(buf, "GPU: ~0%% (GDI) | VRAM: %.1f MB", vramMB);
	TextOutA(hdc, boxX + 12, boxY + 110, buf, len);

	// Line 7: GDI Handles & Resolution
	SetTextColor(hdc, RGB(140, 170, 200));
	len = sprintf_s(buf, "GDI: %lu objs | Res: %dx%d", gdiHandles, width, height);
	TextOutA(hdc, boxX + 12, boxY + 130, buf, len);

	SelectObject(hdc, oldFont);
}

struct FrameJob {
	HWND hwnd = NULL;
	ScreenData* data = nullptr;
	const ScreensaverDef* def = nullptr;
	int mode = 0;
	RECT rect = { 0, 0, 0, 0 };
	bool showHud = false;
};

// Main thread: makes sure the window has a back buffer of the right size and fills in the job.
static bool PrepareFrame(HWND hwnd, FrameJob& job)
{
	ScreenData* data = (ScreenData*)GetWindowLongPtr(hwnd, GWLP_USERDATA);
	if (!data) return false;

	RECT rect;
	GetClientRect(hwnd, &rect);
	const int width = rect.right - rect.left;
	const int height = rect.bottom - rect.top;
	if (width <= 0 || height <= 0) return false;

	if (!data->backDC || data->backW != width || data->backH != height) {
		data->ReleaseBackBuffer();
		HDC hdc = GetDC(hwnd);
		data->backDC = CreateCompatibleDC(hdc);
		data->backBmp = CreateBackBuffer(hdc, width, height);
		data->backOldBmp = SelectObject(data->backDC, data->backBmp);
		ReleaseDC(hwnd, hdc);
		data->backW = width;
		data->backH = height;
		data->fullRedraw = true;
	}

	job.hwnd = hwnd;
	job.data = data;
	job.mode = data->isPreview ? 0 : (data->isPrimary ? g_ModePrimary : g_ModeSecondary);
	job.def = ScreensaverRegistry::GetById(job.mode);
	job.rect = rect;
	job.showHud = g_ShowDebugHUD && !data->isPreview;
	if (data->hudShown && !job.showHud) data->fullRedraw = true;
	return true;
}

// Any thread: renders one frame into the window's back buffer. Touches only the job's ScreenData.
static void RenderFrame(const FrameJob& job)
{
	ScreenData* data = job.data;
	HDC memDC = data->backDC;
	const int width = job.rect.right - job.rect.left;
	const int height = job.rect.bottom - job.rect.top;
	int savedDC = SaveDC(memDC);
	const Frame frame = FrameFromDC(memDC);

	if (!job.def || !job.def->skipsClear) {
		ClearFrame(frame, ToIRect(job.rect));
	}
	SetBkMode(memDC, OPAQUE);
	SetBkColor(memDC, RGB(0, 0, 0));

	RenderContext ctx;
	ctx.hdc = memDC;
	ctx.data = data;
	ctx.width = width;
	ctx.height = height;
	ctx.rect = job.rect;
	ctx.frame = frame;

	if (data->cachedCharWidth > 0 && data->cachedCharHeight > 0) {
		ctx.charWidth = data->cachedCharWidth;
		ctx.charHeight = data->cachedCharHeight;
		ctx.termCols = width / data->cachedCharWidth;
		ctx.termRows = height / data->cachedCharHeight;
	}

	LARGE_INTEGER tStart, tEnd;
	const LONGLONG qpf = GetQpf();
	QueryPerformanceCounter(&tStart);

	if (data->lastFrameQpc != 0) {
		float dt = static_cast<float>(static_cast<double>(tStart.QuadPart - data->lastFrameQpc) / static_cast<double>(qpf));
		if (dt < 0.001f) dt = 0.001f;
		if (dt > 0.2f) dt = 0.2f;
		ctx.deltaTime = dt;
	} else {
		ctx.deltaTime = 0.033f;
	}
	data->lastFrameQpc = tStart.QuadPart;
	ctx.totalTime = (double)(NowMs() - data->startTime) / 1000.0;
	ctx.frameIndex = data->frameCounter;

	data->BeginFrameDamage();
	if (job.def && job.def->render) {
		job.def->render(ctx);
	}

	QueryPerformanceCounter(&tEnd);
	double frameMs = (double)(tEnd.QuadPart - tStart.QuadPart) * 1000.0 / (double)qpf;
	data->lastRenderTimeMs = frameMs;
	if (data->avgRenderTimeMs <= 0.0) data->avgRenderTimeMs = frameMs;
	else data->avgRenderTimeMs = data->avgRenderTimeMs * 0.9 + frameMs * 0.1;

	data->frameCounter++;
	DWORD now = NowMs32();
	if (now - data->lastFpsUpdateTick >= 500) {
		data->currentFps = (data->frameCounter * 1000.0) / (double)(now - data->lastFpsUpdateTick);
		data->frameCounter = 0;
		data->lastFpsUpdateTick = now;
	}

	RestoreDC(memDC, savedDC);
	// GDI batches drawing per thread; the main thread copies this buffer to the screen next.
	GdiFlush();
}

// Main thread: draws the HUD and asks Windows to repaint the parts of the window that changed.
static void FinishFrame(const FrameJob& job)
{
	ScreenData* data = job.data;
	if (data->fullRedraw) data->dirtyAll = true;
	data->fullRedraw = false;

	if (job.showHud) {
		int savedDC = SaveDC(data->backDC);
		DrawDebugHUD(data->backDC, data, job.rect.right - job.rect.left, job.rect.bottom - job.rect.top, job.mode);
		RestoreDC(data->backDC, savedDC);
		data->dirtyAll = true;
	}
	data->hudShown = job.showHud;

	if (data->dirtyAll) {
		InvalidateRect(job.hwnd, NULL, FALSE);
	} else {
		for (const RECT& r : data->dirtyRects) InvalidateRect(job.hwnd, &r, FALSE);
	}
}

static void CALLBACK RenderFrameWork(PTP_CALLBACK_INSTANCE, PVOID context, PTP_WORK)
{
	// Rand() keeps its state per thread; seed each pool thread so monitors don't share a sequence.
	thread_local bool seeded = false;
	if (!seeded) {
		SeedRand(static_cast<unsigned int>(time(NULL)) ^ (GetCurrentThreadId() * 2654435761u));
		seeded = true;
	}
	RenderFrame(*static_cast<const FrameJob*>(context));
}

// Renders a frame for every window. With several monitors each one renders on its own
// thread-pool thread while the main thread renders the first, so a slow saver on one screen
// doesn't hold back the others. A single window renders inline with no threading at all.
static void RenderFrames(const std::vector<HWND>& windows)
{
	std::vector<FrameJob> jobs;
	jobs.reserve(windows.size());
	for (HWND hwnd : windows) {
		FrameJob job;
		if (PrepareFrame(hwnd, job)) jobs.push_back(job);
	}
	if (jobs.empty()) return;

	std::vector<PTP_WORK> works;
	for (size_t i = 1; i < jobs.size(); ++i) {
		PTP_WORK work = CreateThreadpoolWork(RenderFrameWork, &jobs[i], nullptr);
		if (work) {
			SubmitThreadpoolWork(work);
			works.push_back(work);
		} else {
			RenderFrame(jobs[i]);
		}
	}
	RenderFrame(jobs[0]);
	for (PTP_WORK work : works) {
		WaitForThreadpoolWorkCallbacks(work, FALSE);
		CloseThreadpoolWork(work);
	}

	for (const FrameJob& job : jobs) FinishFrame(job);
}

// Copies the invalid parts of the window from its back buffer.
static void PresentWindow(HWND hWnd, ScreenData* data)
{
	HRGN updateRgn = CreateRectRgn(0, 0, 0, 0);
	const int rgnKind = updateRgn ? GetUpdateRgn(hWnd, updateRgn, FALSE) : ERROR;

	PAINTSTRUCT ps;
	HDC hdc = BeginPaint(hWnd, &ps);
	if (data && data->backDC) {
		std::vector<unsigned char> rgnBytes;
		if (rgnKind == COMPLEXREGION) {
			const DWORD size = GetRegionData(updateRgn, 0, NULL);
			rgnBytes.resize(size);
			if (size == 0 || GetRegionData(updateRgn, size, reinterpret_cast<RGNDATA*>(rgnBytes.data())) != size) {
				rgnBytes.clear();
			}
		}
		if (!rgnBytes.empty()) {
			const RGNDATA* rd = reinterpret_cast<const RGNDATA*>(rgnBytes.data());
			const RECT* rects = reinterpret_cast<const RECT*>(rd->Buffer);
			for (DWORD i = 0; i < rd->rdh.nCount; ++i) {
				const RECT& r = rects[i];
				BitBlt(hdc, r.left, r.top, r.right - r.left, r.bottom - r.top, data->backDC, r.left, r.top, SRCCOPY);
			}
		} else {
			const RECT& r = ps.rcPaint;
			BitBlt(hdc, r.left, r.top, r.right - r.left, r.bottom - r.top, data->backDC, r.left, r.top, SRCCOPY);
		}
	}
	EndPaint(hWnd, &ps);
	if (updateRgn) DeleteObject(updateRgn);
}

LRESULT CALLBACK WndProc(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam)
{
	static POINT initialMousePos;
	static bool mouseInitialized = false;

	ScreenData* data = (ScreenData*)GetWindowLongPtr(hWnd, GWLP_USERDATA);

	switch (message)
	{
	case WM_NCCREATE:
	{
		CREATESTRUCT* cs = (CREATESTRUCT*)lParam;
		ScreenData* newData = new ScreenData();
		newData->isPrimary = (bool)cs->lpCreateParams;
		newData->isPreview = (cs->style & WS_CHILD) != 0;
		SetWindowLongPtr(hWnd, GWLP_USERDATA, (LONG_PTR)newData);
		return DefWindowProc(hWnd, message, wParam, lParam);
	}
	case WM_CREATE:
		if (data) {
			data->hFont = CreateFontA(data->isPreview ? 10 : g_TextSize, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
				OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY,
				FIXED_PITCH | FF_MODERN, "Consolas");
			if (data->hFont) {
				HDC tmpDC = GetDC(hWnd);
				if (tmpDC) {
					TEXTMETRIC tm;
					HGDIOBJ oldF = SelectObject(tmpDC, data->hFont);
					if (GetTextMetrics(tmpDC, &tm) && tm.tmAveCharWidth > 0 && tm.tmHeight > 0) {
						data->cachedCharWidth = tm.tmAveCharWidth;
						data->cachedCharHeight = tm.tmHeight;
					}
					SelectObject(tmpDC, oldF);
					ReleaseDC(hWnd, tmpDC);
				}
			}

			data->startTime = NowMs();
			if (data->isPreview) {
				SetTimer(hWnd, 1, 33, NULL);
			}
		}
		break;
	case WM_TIMER:
		RenderFrames({ hWnd });
		break;
	case WM_PAINT:
	{
		if (data) {
			RECT rect;
			GetClientRect(hWnd, &rect);
			if (!data->backDC || data->backW != rect.right - rect.left || data->backH != rect.bottom - rect.top) {
				RenderFrames({ hWnd });
			}
		}
		PresentWindow(hWnd, data);
	}
	break;
	case WM_MOUSEMOVE:
	{
		if (data && data->isPreview) break;
		POINT pt = { LOWORD(lParam), HIWORD(lParam) };
		if (!mouseInitialized) {
			initialMousePos = pt;
			mouseInitialized = true;
		}
		else if (abs(pt.x - initialMousePos.x) > 5 || abs(pt.y - initialMousePos.y) > 5) {
			PostQuitMessage(0);
		}
	}
	break;
	case WM_KEYDOWN:
		if (wParam == VK_F5) {
			g_ShowDebugHUD = !g_ShowDebugHUD;
			InvalidateRect(hWnd, NULL, FALSE);
			break;
		}
	case WM_LBUTTONDOWN:
	case WM_RBUTTONDOWN:
		if (data && !data->isPreview) PostQuitMessage(0);
		break;
	case WM_DISPLAYCHANGE:
		if (data && !data->isPreview) {
			g_DisplayChangePending = true;
		}
		break;
	case WM_DESTROY:
		g_MonitorWindows.erase(std::remove(g_MonitorWindows.begin(), g_MonitorWindows.end(), hWnd), g_MonitorWindows.end());
		if (data) {
			data->ReleaseBackBuffer();
			data->ReleaseHudResources();
			if (data->hFont) DeleteObject(data->hFont);
			delete data;
			SetWindowLongPtr(hWnd, GWLP_USERDATA, 0);
		}
		if (!g_ReconcilingMonitors) {
			PostQuitMessage(0);
		}
		break;
	default:
		return DefWindowProc(hWnd, message, wParam, lParam);
	}
	return 0;
}

