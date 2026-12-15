#include "Host.h"
#include "HostScreen.h"
#include "Settings.h"
#include "ScreensaverRegistry.h"
#include <algorithm>
#include <cstdlib>

namespace {

std::vector<HWND> s_windows;
bool s_force4K = false;
bool s_reconcileRequested = false;
bool s_removingWindows = false;

struct MonitorDesc {
	RECT rect;
	bool isPrimary;
};

BOOL CALLBACK AddMonitor(HMONITOR monitor, HDC, LPRECT, LPARAM list)
{
	MONITORINFO mi = { sizeof(mi) };
	if (GetMonitorInfo(monitor, &mi)) {
		reinterpret_cast<std::vector<MonitorDesc>*>(list)->push_back({ mi.rcMonitor, (mi.dwFlags & MONITORINFOF_PRIMARY) != 0 });
	}
	return TRUE;
}

std::vector<MonitorDesc> EnumerateMonitors()
{
	std::vector<MonitorDesc> monitors;
	EnumDisplayMonitors(NULL, NULL, AddMonitor, reinterpret_cast<LPARAM>(&monitors));
	return monitors;
}

// Captures a monitor's desktop before its window is created and builds an 8x8-cell obstacle
// map (0 = flat/empty margin, 1 = text/icons/edges) so transparent savers can route around UI.
void CaptureDesktopObstacles(const RECT& rect, int& outW, int& outH, std::vector<uint8_t>& outGrid)
{
	outW = 0;
	outH = 0;
	outGrid.clear();
	const int w = rect.right - rect.left;
	const int h = rect.bottom - rect.top;
	if (w < 16 || h < 16) return;

	HDC hdcScreen = GetDC(NULL);
	if (!hdcScreen) return;
	HDC memDC = CreateCompatibleDC(hdcScreen);
	HBITMAP bmp = memDC ? CreateCompatibleBitmap(hdcScreen, w, h) : NULL;
	if (!memDC || !bmp) {
		if (bmp) DeleteObject(bmp);
		if (memDC) DeleteDC(memDC);
		ReleaseDC(NULL, hdcScreen);
		return;
	}

	HGDIOBJ oldBmp = SelectObject(memDC, bmp);
	BitBlt(memDC, 0, 0, w, h, hdcScreen, rect.left, rect.top, SRCCOPY);
	SelectObject(memDC, oldBmp);

	BITMAPINFO bmi = {};
	bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
	bmi.bmiHeader.biWidth = w;
	bmi.bmiHeader.biHeight = -h;
	bmi.bmiHeader.biPlanes = 1;
	bmi.bmiHeader.biBitCount = 32;
	bmi.bmiHeader.biCompression = BI_RGB;

	std::vector<uint32_t> px(static_cast<size_t>(w) * h);
	const int got = GetDIBits(memDC, bmp, 0, static_cast<UINT>(h), px.data(), &bmi, DIB_RGB_COLORS);
	DeleteObject(bmp);
	DeleteDC(memDC);
	ReleaseDC(NULL, hdcScreen);
	if (got == 0) return;

	constexpr int kCell = 8;
	const int gw = w / kCell;
	const int gh = h / kCell;
	if (gw <= 0 || gh <= 0) return;

	std::vector<uint8_t> raw(static_cast<size_t>(gw) * gh, 0);
	auto luma = [](uint32_t c) -> int {
		const int r = static_cast<int>((c >> 16) & 0xFF);
		const int g = static_cast<int>((c >> 8) & 0xFF);
		const int b = static_cast<int>(c & 0xFF);
		return (r * 77 + g * 150 + b * 29) >> 8;
	};

	for (int gy = 0; gy < gh; ++gy) {
		for (int gx = 0; gx < gw; ++gx) {
			const int x0 = gx * kCell;
			const int y0 = gy * kCell;
			int minL = 255;
			int maxL = 0;
			int maxEdge = 0;
			for (int dy = 0; dy < kCell; dy += 2) {
				const uint32_t* row = px.data() + static_cast<size_t>(y0 + dy) * w + x0;
				for (int dx = 0; dx < kCell; dx += 2) {
					const int l = luma(row[dx]);
					if (l < minL) minL = l;
					if (l > maxL) maxL = l;
					if (dx + 2 < kCell) {
						const int d = std::abs(l - luma(row[dx + 2]));
						if (d > maxEdge) maxEdge = d;
					}
				}
			}
			// Mark cells with text/icon contrast or sharp edges as obstacles.
			if ((maxL - minL) > 22 || maxEdge > 18) {
				raw[static_cast<size_t>(gy) * gw + gx] = 1;
			}
		}
	}

	// Dilate by 1 cell so PCB traces keep a clean margin around text and windows.
	outW = gw;
	outH = gh;
	outGrid.assign(static_cast<size_t>(gw) * gh, 0);
	for (int gy = 0; gy < gh; ++gy) {
		for (int gx = 0; gx < gw; ++gx) {
			if (!raw[static_cast<size_t>(gy) * gw + gx]) continue;
			for (int oy = -1; oy <= 1; ++oy) {
				const int ny = gy + oy;
				if (ny < 0 || ny >= gh) continue;
				for (int ox = -1; ox <= 1; ++ox) {
					const int nx = gx + ox;
					if (nx < 0 || nx >= gw) continue;
					outGrid[static_cast<size_t>(ny) * gw + nx] = 1;
				}
			}
		}
	}
}

void OpenWindow(const RECT& rect, bool isPrimary)
{
	int gw = 0, gh = 0;
	std::vector<uint8_t> obstacles;
	const int mode = isPrimary ? g_ModePrimary : g_ModeSecondary;
	const ScreensaverDef* def = ScreensaverRegistry::GetById(mode);
	if (def && def->transparent) {
		CaptureDesktopObstacles(rect, gw, gh, obstacles);
	}
	if (HWND hwnd = CreateScreenWindow(rect, isPrimary)) {
		if (!obstacles.empty()) {
			if (auto* data = reinterpret_cast<HostScreen*>(GetWindowLongPtr(hwnd, GWLP_USERDATA))) {
				data->desktopGridW = gw;
				data->desktopGridH = gh;
				data->desktopObstacles = std::move(obstacles);
			}
		}
		s_windows.push_back(hwnd);
	}
}

// Moves the existing windows onto the current monitors, closing extra ones and opening
// windows for new monitors.
void ReconcileMonitorWindows()
{
	if (s_force4K) return;
	const std::vector<MonitorDesc> monitors = EnumerateMonitors();
	if (monitors.empty()) return;

	s_windows.erase(std::remove_if(s_windows.begin(), s_windows.end(),
		[](HWND hwnd) { return !IsWindow(hwnd); }), s_windows.end());

	const size_t shared = (std::min)(s_windows.size(), monitors.size());
	for (size_t i = 0; i < shared; ++i) {
		HWND hwnd = s_windows[i];
		if (auto* data = reinterpret_cast<HostScreen*>(GetWindowLongPtr(hwnd, GWLP_USERDATA))) {
			data->isPrimary = monitors[i].isPrimary;
		}
		const RECT& r = monitors[i].rect;
		SetWindowPos(hwnd, HWND_TOPMOST, r.left, r.top, r.right - r.left, r.bottom - r.top,
			SWP_NOACTIVATE | SWP_SHOWWINDOW);
		InvalidateRect(hwnd, NULL, FALSE);
	}

	s_removingWindows = true;
	while (s_windows.size() > monitors.size()) {
		HWND extra = s_windows.back();
		s_windows.pop_back();
		DestroyWindow(extra);
	}
	s_removingWindows = false;

	for (size_t i = s_windows.size(); i < monitors.size(); ++i) OpenWindow(monitors[i].rect, monitors[i].isPrimary);
}

} // namespace

void CreateMonitorWindows(bool force4K)
{
	s_force4K = force4K;
	if (force4K) {
		OpenWindow({ 0, 0, 3840, 2160 }, true);
	} else {
		for (const MonitorDesc& m : EnumerateMonitors()) OpenWindow(m.rect, m.isPrimary);
	}
	ShowCursor(FALSE);
}

const std::vector<HWND>& MonitorWindows()
{
	return s_windows;
}

void RequestMonitorReconcile()
{
	s_reconcileRequested = true;
}

void ReconcileMonitorsIfRequested()
{
	if (!s_reconcileRequested) return;
	s_reconcileRequested = false;
	ReconcileMonitorWindows();
}

bool ForgetMonitorWindow(HWND hwnd)
{
	s_windows.erase(std::remove(s_windows.begin(), s_windows.end(), hwnd), s_windows.end());
	return !s_removingWindows;
}
