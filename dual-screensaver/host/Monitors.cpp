#include "Host.h"
#include "HostScreen.h"
#include "Settings.h"
#include "ScreensaverRegistry.h"
#include <dwmapi.h>
#include <algorithm>
#include <cstdlib>
#include <cwchar>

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
// Window row where a taskbar shown along the bottom of monitor `rect` begins, or 0 when
// there is none there: docked on another edge, auto-hidden (only a thin sliver stays on
// screen) or not on this desktop (the idle screen-saver desktop has no taskbar). The forced
// 4K window is on no real monitor.
int VisibleTaskbarTop(const RECT& rect)
{
	if (s_force4K) return 0;
	struct Search {
		RECT monitor;
		int top;
	} search = { rect, 0 };
	EnumWindows([](HWND hwnd, LPARAM param) -> BOOL {
		wchar_t cls[32] = {};
		if (!GetClassNameW(hwnd, cls, 32)) return TRUE;
		if (wcscmp(cls, L"Shell_TrayWnd") != 0 && wcscmp(cls, L"Shell_SecondaryTrayWnd") != 0) return TRUE;
		RECT bar;
		if (!IsWindowVisible(hwnd) || !GetWindowRect(hwnd, &bar)) return TRUE;
		auto* s = reinterpret_cast<Search*>(param);
		const RECT& m = s->monitor;
		const bool spansWidth = bar.left <= m.left + 8 && bar.right >= m.right - 8;
		const bool atBottom = bar.bottom >= m.bottom - 2 && bar.top > (m.top + m.bottom) / 2;
		if (spansWidth && atBottom && m.bottom - bar.top >= 16) {
			s->top = static_cast<int>(bar.top - m.top);
		}
		return TRUE;
	}, reinterpret_cast<LPARAM>(&search));
	return search.top;
}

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

// Collects visible, unobstructed top edges of open windows on `rect` in Z-order so
// transparent walkers can stand on real titlebars and drop onto lower windows or the taskbar.
void CaptureDesktopPlatforms(const RECT& rect, std::vector<IRect>& outPlatforms)
{
	outPlatforms.clear();
	const int monW = rect.right - rect.left;
	const int monH = rect.bottom - rect.top;
	if (monW < 64 || monH < 64) return;

	struct EnumCtx {
		RECT monRect;
		std::vector<IRect> occluders;
		std::vector<IRect> platforms;
	} ctx;
	ctx.monRect = rect;

	EnumWindows([](HWND hwnd, LPARAM lp) -> BOOL {
		if (!IsWindowVisible(hwnd) || IsIconic(hwnd)) return TRUE;
		const LONG exStyle = GetWindowLong(hwnd, GWL_EXSTYLE);
		if (exStyle & WS_EX_TOOLWINDOW) return TRUE;

		DWORD cloaked = 0;
		if (SUCCEEDED(DwmGetWindowAttribute(hwnd, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) && cloaked != 0) {
			return TRUE;
		}

		RECT wr = {};
		if (FAILED(DwmGetWindowAttribute(hwnd, DWMWA_EXTENDED_FRAME_BOUNDS, &wr, sizeof(wr)))) {
			if (!GetWindowRect(hwnd, &wr)) return TRUE;
		}

		auto* c = reinterpret_cast<EnumCtx*>(lp);
		const int monW = c->monRect.right - c->monRect.left;
		const int monH = c->monRect.bottom - c->monRect.top;
		const IRect local = {
			(std::max)(0, static_cast<int>(wr.left - c->monRect.left)),
			(std::max)(0, static_cast<int>(wr.top - c->monRect.top)),
			(std::min)(monW, static_cast<int>(wr.right - c->monRect.left)),
			(std::min)(monH, static_cast<int>(wr.bottom - c->monRect.top))
		};
		if (local.right - local.left < 60 || local.bottom - local.top < 32) return TRUE;

		// Top edge is a walkable platform if there is headroom above it and it's above the floor.
		const int rawTop = static_cast<int>(wr.top - c->monRect.top);
		if (rawTop >= 24 && rawTop < monH - 24) {
			std::vector<std::pair<int, int>> segs = { { local.left, local.right } };
			for (const IRect& occ : c->occluders) {
				if (rawTop < occ.top || rawTop >= occ.bottom) continue;
				std::vector<std::pair<int, int>> next;
				for (const auto& s : segs) {
					if (occ.right <= s.first || occ.left >= s.second) {
						next.push_back(s);
					} else {
						if (occ.left > s.first) next.push_back({ s.first, occ.left });
						if (occ.right < s.second) next.push_back({ occ.right, s.second });
					}
				}
				segs.swap(next);
				if (segs.empty()) break;
			}
			for (const auto& s : segs) {
				if (s.second - s.first >= 48) {
					c->platforms.push_back({ s.first, rawTop, s.second, local.bottom });
				}
			}
		}

		c->occluders.push_back(local);
		return TRUE;
	}, reinterpret_cast<LPARAM>(&ctx));

	outPlatforms = std::move(ctx.platforms);

	// Also scan the desktop for strong horizontal UI ledges (tab/address bars, toolbars,
	// panel dividers inside maximized windows) so walkers have platforms everywhere.
	if (HDC hdcScreen = GetDC(NULL)) {
		HDC memDC = CreateCompatibleDC(hdcScreen);
		HBITMAP bmp = memDC ? CreateCompatibleBitmap(hdcScreen, monW, monH) : NULL;
		if (memDC && bmp) {
			HGDIOBJ oldBmp = SelectObject(memDC, bmp);
			BitBlt(memDC, 0, 0, monW, monH, hdcScreen, rect.left, rect.top, SRCCOPY);
			SelectObject(memDC, oldBmp);

			BITMAPINFO bmi = {};
			bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
			bmi.bmiHeader.biWidth = monW;
			bmi.bmiHeader.biHeight = -monH;
			bmi.bmiHeader.biPlanes = 1;
			bmi.bmiHeader.biBitCount = 32;
			bmi.bmiHeader.biCompression = BI_RGB;

			std::vector<uint32_t> px(static_cast<size_t>(monW) * monH);
			if (GetDIBits(memDC, bmp, 0, static_cast<UINT>(monH), px.data(), &bmi, DIB_RGB_COLORS)) {
				auto luma = [](uint32_t c) -> int {
					return (static_cast<int>((c >> 16) & 0xFF) * 77 +
					        static_cast<int>((c >> 8) & 0xFF) * 150 +
					        static_cast<int>(c & 0xFF) * 29) >> 8;
				};
				const int yMax = monH - 56;
				const int minSegW = (std::max)(90, monW / 12);
				for (int y = 28; y < yMax; y += 3) {
					const uint32_t* rPrev = px.data() + static_cast<size_t>(y - 1) * monW;
					const uint32_t* rCur = px.data() + static_cast<size_t>(y) * monW;
					int runStart = -1;
					for (int x = 0; x < monW; x += 4) {
						const int d = std::abs(luma(rCur[x]) - luma(rPrev[x]));
						if (d >= 14) {
							if (runStart < 0) runStart = x;
						} else {
							if (runStart >= 0 && (x - runStart) >= minSegW) {
								bool tooClose = false;
								for (const IRect& p : outPlatforms) {
									if (std::abs(p.top - y) < 28 &&
									    !(x <= p.left || runStart >= p.right)) {
										tooClose = true;
										break;
									}
								}
								if (!tooClose) {
									outPlatforms.push_back({ runStart, y, x, monH });
								}
							}
							runStart = -1;
						}
					}
					if (runStart >= 0 && (monW - runStart) >= minSegW) {
						bool tooClose = false;
						for (const IRect& p : outPlatforms) {
							if (std::abs(p.top - y) < 28 && !(monW <= p.left || runStart >= p.right)) {
								tooClose = true;
								break;
							}
						}
						if (!tooClose) {
							outPlatforms.push_back({ runStart, y, monW, monH });
						}
					}
					if (outPlatforms.size() >= 18) break;
				}
			}
		}
		if (bmp) DeleteObject(bmp);
		if (memDC) DeleteDC(memDC);
		ReleaseDC(NULL, hdcScreen);
	}

	// The taskbar, or the bottom of the screen without one, is the base floor platform.
	const int taskbarTop = VisibleTaskbarTop(rect);
	const int floorY = taskbarTop > 0 ? taskbarTop : monH;
	outPlatforms.push_back({ 0, floorY, monW, monH });
}

void OpenWindow(const RECT& rect, bool isPrimary)
{
	int gw = 0, gh = 0;
	std::vector<uint8_t> obstacles;
	std::vector<IRect> platforms;
	const int mode = isPrimary ? g_ModePrimary : g_ModeSecondary;
	const ScreensaverDef* def = ScreensaverRegistry::GetById(mode);
	if (def && def->IsTransparent()) {
		if (def->id == 45) CaptureDesktopObstacles(rect, gw, gh, obstacles);
		else if (def->id == 46) CaptureDesktopPlatforms(rect, platforms);
	}
	if (HWND hwnd = CreateScreenWindow(rect, isPrimary)) {
		if (auto* data = reinterpret_cast<HostScreen*>(GetWindowLongPtr(hwnd, GWLP_USERDATA))) {
			data->workBottom = VisibleTaskbarTop(rect);
			data->desktopGridW = gw;
			data->desktopGridH = gh;
			data->desktopObstacles = std::move(obstacles);
			data->desktopPlatforms = std::move(platforms);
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
			data->workBottom = VisibleTaskbarTop(monitors[i].rect);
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
