#include "Host.h"
#include "HostScreen.h"
#include "Settings.h"
#include "ScreensaverRegistry.h"
#include "Clock.h"
#include <dwmapi.h>
#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cwchar>
#include <future>

#ifndef WDA_EXCLUDEFROMCAPTURE
#define WDA_EXCLUDEFROMCAPTURE 0x00000011
#endif

namespace {

std::vector<HWND> s_windows;
bool s_force4K = false;
bool s_reconcileRequested = false;
bool s_removingWindows = false;
constexpr int WALKERS_ID = 46;
constexpr int MELT_ID = 48;
constexpr int SNOW_ID = 49;
constexpr int FIFTEEN_ID = 50;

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

// Visible, unobstructed top edges of open windows on `rect` in Z-order, so walkers can stand
// on real titlebars and drop onto lower windows. Skips this program's own windows.
std::vector<DesktopPlatform> CaptureWindowPlatforms(const RECT& rect)
{
	struct EnumCtx {
		RECT monRect;
		DWORD ownPid;
		std::vector<IRect> occluders;
		std::vector<DesktopPlatform> platforms;
	} ctx;
	ctx.monRect = rect;
	ctx.ownPid = GetCurrentProcessId();

	EnumWindows([](HWND hwnd, LPARAM lp) -> BOOL {
		auto* c = reinterpret_cast<EnumCtx*>(lp);
		if (!IsWindowVisible(hwnd) || IsIconic(hwnd)) return TRUE;
		const LONG exStyle = GetWindowLong(hwnd, GWL_EXSTYLE);
		if (exStyle & WS_EX_TOOLWINDOW) return TRUE;
		DWORD pid = 0;
		GetWindowThreadProcessId(hwnd, &pid);
		if (pid == c->ownPid) return TRUE;

		DWORD cloaked = 0;
		if (SUCCEEDED(DwmGetWindowAttribute(hwnd, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) && cloaked != 0) {
			return TRUE;
		}

		RECT wr = {};
		if (FAILED(DwmGetWindowAttribute(hwnd, DWMWA_EXTENDED_FRAME_BOUNDS, &wr, sizeof(wr)))) {
			if (!GetWindowRect(hwnd, &wr)) return TRUE;
		}

		const int monW = c->monRect.right - c->monRect.left;
		const int monH = c->monRect.bottom - c->monRect.top;
		const IRect raw = {
			static_cast<int>(wr.left - c->monRect.left), static_cast<int>(wr.top - c->monRect.top),
			static_cast<int>(wr.right - c->monRect.left), static_cast<int>(wr.bottom - c->monRect.top)
		};
		const IRect local = {
			(std::max)(0, raw.left), (std::max)(0, raw.top), (std::min)(monW, raw.right), (std::min)(monH, raw.bottom)
		};
		if (local.right - local.left < 60 || local.bottom - local.top < 32) return TRUE;

		// Top edge is a walkable platform if there is headroom above it and it's above the floor.
		if (raw.top >= 24 && raw.top < monH - 24) {
			std::vector<std::pair<int, int>> segs = { { local.left, local.right } };
			for (const IRect& occ : c->occluders) {
				if (raw.top < occ.top || raw.top >= occ.bottom) continue;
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
			// A side can be climbed when no window in front covers it and there is room beside it.
			auto sideClear = [&](int x) {
				if (x < 16 || x > monW - 16) return false;
				for (const IRect& occ : c->occluders) {
					if (x >= occ.left - 1 && x <= occ.right && occ.top < local.bottom && occ.bottom > raw.top) return false;
				}
				return true;
			};
			const bool leftClear = sideClear(raw.left);
			const bool rightClear = sideClear(raw.right);
			for (const auto& s : segs) {
				if (s.second - s.first < 48) continue;
				DesktopPlatform p;
				p.rect = { s.first, raw.top, s.second, local.bottom };
				p.owner = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(hwnd));
				p.ownerLeft = raw.left;
				p.climbLeft = leftClear && s.first == raw.left;
				p.climbRight = rightClear && s.second == raw.right;
				c->platforms.push_back(p);
			}
		}

		c->occluders.push_back(local);
		return TRUE;
	}, reinterpret_cast<LPARAM>(&ctx));

	return std::move(ctx.platforms);
}

// A point-sampled copy of part of the screen in a DIB section the scan reads directly.
struct SampledCopy {
	HDC dc = NULL;
	HBITMAP bmp = NULL;
	HGDIOBJ oldBmp = NULL;
	const uint32_t* px = nullptr;

	SampledCopy(HDC screen, int w, int h) {
		dc = CreateCompatibleDC(screen);
		if (!dc) return;
		BITMAPINFO bmi = {};
		bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
		bmi.bmiHeader.biWidth = w;
		bmi.bmiHeader.biHeight = -h;
		bmi.bmiHeader.biPlanes = 1;
		bmi.bmiHeader.biBitCount = 32;
		bmi.bmiHeader.biCompression = BI_RGB;
		void* bits = nullptr;
		bmp = CreateDIBSection(dc, &bmi, DIB_RGB_COLORS, &bits, NULL, 0);
		if (!bmp) return;
		px = static_cast<const uint32_t*>(bits);
		oldBmp = SelectObject(dc, bmp);
		SetStretchBltMode(dc, COLORONCOLOR);
	}
	~SampledCopy() {
		if (oldBmp) SelectObject(dc, oldBmp);
		if (bmp) DeleteObject(bmp);
		if (dc) DeleteDC(dc);
	}
	SampledCopy(const SampledCopy&) = delete;
	SampledCopy& operator=(const SampledCopy&) = delete;
};

// Lines found in the screen's pixels: horizontal ledges (tab and address bars, toolbars, panel
// dividers) to stand on and vertical walls (panel edges, sidebars, scrollbars) to climb.
struct ContentLines {
	std::vector<IRect> ledges; // left..right at top (bottom == top)
	std::vector<IRect> walls;  // x = left (right == left + 1), from top to bottom
};

// Finds the lines in point-sampled copies of the monitor: every third row against the row
// above it (every fourth column) for ledges, and every second column against the one two to
// its left (every fourth row) for walls, so a 4K screen needs about 3 MB. The caller hides its
// own windows from capture first. Safe to call from any thread.
ContentLines ScanContent(const RECT& rect)
{
	constexpr int FIRST_ROW = 28;
	constexpr int LEDGE_ROW_STEP = 3;
	constexpr int LEDGE_COL_STEP = 4;
	constexpr int WALL_COL_STEP = 2;
	constexpr int WALL_ROW_STEP = 4;
	constexpr size_t MAX_LINES = 64;
	constexpr int EDGE_CONTRAST = 14;
	ContentLines lines;
	const int monW = rect.right - rect.left;
	const int monH = rect.bottom - rect.top;
	const int scanH = monH - 56 - FIRST_ROW;
	const int ledgeCols = monW / LEDGE_COL_STEP;
	const int ledgeRows = scanH / LEDGE_ROW_STEP;
	const int wallCols = monW / WALL_COL_STEP;
	const int wallRows = scanH / WALL_ROW_STEP;
	if (ledgeCols <= 1 || ledgeRows <= 1 || wallCols <= 1 || wallRows <= 1) return lines;

	auto luma = [](uint32_t c) -> int {
		return (static_cast<int>((c >> 16) & 0xFF) * 77 +
		        static_cast<int>((c >> 8) & 0xFF) * 150 +
		        static_cast<int>(c & 0xFF) * 29) >> 8;
	};
	HDC hdcScreen = GetDC(NULL);
	if (!hdcScreen) return lines;
	{
		SampledCopy cur(hdcScreen, ledgeCols, ledgeRows);
		SampledCopy above(hdcScreen, ledgeCols, ledgeRows);
		SampledCopy across(hdcScreen, wallCols, wallRows);
		const int top = rect.top + FIRST_ROW;
		if (cur.px && above.px && across.px &&
		    StretchBlt(cur.dc, 0, 0, ledgeCols, ledgeRows, hdcScreen, rect.left, top,
		               ledgeCols * LEDGE_COL_STEP, ledgeRows * LEDGE_ROW_STEP, SRCCOPY) &&
		    StretchBlt(above.dc, 0, 0, ledgeCols, ledgeRows, hdcScreen, rect.left, top - 1,
		               ledgeCols * LEDGE_COL_STEP, ledgeRows * LEDGE_ROW_STEP, SRCCOPY) &&
		    StretchBlt(across.dc, 0, 0, wallCols, wallRows, hdcScreen, rect.left, top,
		               wallCols * WALL_COL_STEP, wallRows * WALL_ROW_STEP, SRCCOPY)) {
			GdiFlush();

			const int minLedgeCols = ((std::max)(90, monW / 12) + LEDGE_COL_STEP - 1) / LEDGE_COL_STEP;
			for (int k = 0; k < ledgeRows && lines.ledges.size() < MAX_LINES; ++k) {
				const uint32_t* rCur = cur.px + static_cast<size_t>(k) * ledgeCols;
				const uint32_t* rAbove = above.px + static_cast<size_t>(k) * ledgeCols;
				const int y = FIRST_ROW + k * LEDGE_ROW_STEP;
				int runStart = -1;
				for (int i = 0; i <= ledgeCols; ++i) {
					if (i < ledgeCols && std::abs(luma(rCur[i]) - luma(rAbove[i])) >= EDGE_CONTRAST) {
						if (runStart < 0) runStart = i;
						continue;
					}
					if (runStart >= 0 && i - runStart >= minLedgeCols) {
						lines.ledges.push_back({ runStart * LEDGE_COL_STEP, y, (std::min)(monW, i * LEDGE_COL_STEP), y });
					}
					runStart = -1;
				}
			}

			const int minWallRows = ((std::max)(72, monH / 8) + WALL_ROW_STEP - 1) / WALL_ROW_STEP;
			for (int j = 1; j < wallCols && lines.walls.size() < MAX_LINES; ++j) {
				const int x = j * WALL_COL_STEP;
				int runStart = -1;
				for (int k = 0; k <= wallRows; ++k) {
					const uint32_t* row = across.px + static_cast<size_t>((std::min)(k, wallRows - 1)) * wallCols;
					if (k < wallRows && std::abs(luma(row[j]) - luma(row[j - 1])) >= EDGE_CONTRAST) {
						if (runStart < 0) runStart = k;
						continue;
					}
					if (runStart >= 0 && k - runStart >= minWallRows) {
						const IRect wall = { x, FIRST_ROW + runStart * WALL_ROW_STEP, x + 1, FIRST_ROW + k * WALL_ROW_STEP };
						// One edge often shows in two neighbouring columns; keep the first.
						const bool twin = std::any_of(lines.walls.begin(), lines.walls.end(), [&](const IRect& o) {
							return x - o.left <= 6 && o.top < wall.bottom && o.bottom > wall.top;
						});
						if (!twin) lines.walls.push_back(wall);
					}
					runStart = -1;
				}
			}
		}
	}
	ReleaseDC(NULL, hdcScreen);
	return lines;
}

// The screen's pixels in `screen` as 0x00RRGGBB rows. The caller hides its own windows from
// capture first. Safe to call from any thread.
std::vector<uint32_t> CopyScreen(const RECT& screen)
{
	const int w = screen.right - screen.left;
	const int h = screen.bottom - screen.top;
	std::vector<uint32_t> px;
	if (w <= 0 || h <= 0) return px;
	HDC hdcScreen = GetDC(NULL);
	if (!hdcScreen) return px;
	{
		SampledCopy copy(hdcScreen, w, h);
		if (copy.px && BitBlt(copy.dc, 0, 0, w, h, hdcScreen, screen.left, screen.top, SRCCOPY)) {
			GdiFlush();
			px.assign(copy.px, copy.px + static_cast<size_t>(w) * h);
		}
	}
	ReleaseDC(NULL, hdcScreen);
	return px;
}

// The surfaces walkers see: window top edges, the content ledges not crowding them, and the
// taskbar (or the bottom of the screen without one) as the floor.
std::vector<DesktopPlatform> ComposePlatforms(const RECT& rect, const std::vector<IRect>& ledges)
{
	const int monW = rect.right - rect.left;
	const int monH = rect.bottom - rect.top;
	std::vector<DesktopPlatform> out;
	if (monW < 64 || monH < 64) return out;
	out = CaptureWindowPlatforms(rect);
	for (const IRect& l : ledges) {
		if (out.size() >= 18) break;
		const bool tooClose = std::any_of(out.begin(), out.end(), [&](const DesktopPlatform& p) {
			return std::abs(p.rect.top - l.top) < 28 && l.left < p.rect.right && l.right > p.rect.left;
		});
		if (tooClose) continue;
		DesktopPlatform p;
		p.rect = l;
		p.ledge = true;
		out.push_back(p);
	}
	const int taskbarTop = VisibleTaskbarTop(rect);
	DesktopPlatform floor;
	floor.rect = { 0, taskbarTop > 0 ? taskbarTop : monH, monW, monH };
	out.push_back(floor);
	return out;
}

// The content walls walkers can climb: cut off at the floor, with room on both sides, tall
// enough to be worth it and not doubling a window side (those come with the platforms).
std::vector<IRect> ComposeWalls(const RECT& rect, const std::vector<DesktopPlatform>& platforms,
                                const std::vector<IRect>& walls)
{
	constexpr size_t MAX_WALLS = 12;
	const int monW = rect.right - rect.left;
	const int monH = rect.bottom - rect.top;
	const int floorY = platforms.empty() ? monH : platforms.back().rect.top;
	const int minHeight = (std::max)(72, monH / 8);
	std::vector<IRect> out;
	for (const IRect& w : walls) {
		if (out.size() >= MAX_WALLS) break;
		IRect wall = w;
		wall.bottom = (std::min)(wall.bottom, floorY);
		if (wall.left < 24 || wall.left > monW - 24 || wall.bottom - wall.top < minHeight) continue;
		const bool windowSide = std::any_of(platforms.begin(), platforms.end(), [&](const DesktopPlatform& p) {
			if (p.owner == 0 || p.rect.top >= wall.bottom || p.rect.bottom <= wall.top) return false;
			return std::abs(wall.left - p.ownerLeft) <= 8 || std::abs(wall.left - p.rect.right) <= 8;
		});
		if (!windowSide) out.push_back(wall);
	}
	return out;
}

bool SameLedge(const IRect& a, const IRect& b)
{
	return std::abs(a.top - b.top) <= 2 && std::abs(a.left - b.left) <= 12 && std::abs(a.right - b.right) <= 12;
}

bool SameWall(const IRect& a, const IRect& b)
{
	return std::abs(a.left - b.left) <= 3 && std::abs(a.top - b.top) <= 12 && std::abs(a.bottom - b.bottom) <= 12;
}

// A line appears once two scans in a row see it and goes once two in a row miss it, so
// playing video and half-finished scrolls never become surfaces. Right after windows moved,
// missing lines go at once: they belonged to where the windows used to be.
void UpdateStableLines(StableLines& lines, std::vector<IRect> scan, bool windowsMoved,
                       bool (*same)(const IRect&, const IRect&))
{
	auto has = [same](const std::vector<IRect>& list, const IRect& r) {
		return std::any_of(list.begin(), list.end(), [&](const IRect& o) { return same(o, r); });
	};
	std::vector<IRect> kept;
	for (const IRect& k : lines.kept) {
		if (has(scan, k) || (!windowsMoved && has(lines.seen, k))) kept.push_back(k);
	}
	for (const IRect& r : scan) {
		if (has(lines.seen, r) && !has(kept, r)) kept.push_back(r);
	}
	lines.kept = std::move(kept);
	lines.seen = std::move(scan);
}

bool UsesDesktopSurface(const ScreensaverDef* def)
{
	return def && (def->id == WALKERS_ID || def->id == MELT_ID || def->id == SNOW_ID || def->id == FIFTEEN_ID) && def->IsTransparent();
}

bool WantsPlatforms(const HostScreen* data)
{
	if (!data || data->isPreview) return false;
	const ScreensaverDef* def = ScreensaverRegistry::GetById(data->isPrimary ? g_ModePrimary : g_ModeSecondary);
	return UsesDesktopSurface(def);
}

// Window moves, resizes, opens, closes, minimizes and the taskbar showing or hiding arrive as
// WinEvents; screen content (scrolling, video) has none, so it is rescanned on a timer. The
// screen copies wait on the compositor for tens of milliseconds, so scans run off the frame
// thread and their lines are taken in on a later frame. Screen copies include layered windows,
// so the walkers' windows are hidden from capture while a scan runs (they stay on screen).
struct ContentScan {
	HWND hwnd = NULL;
	RECT rect = {};
	ContentLines lines;
};

// A piece of the desktop a saver asked for, in its window's pixels and on the screen.
struct CopyJob {
	HWND hwnd = NULL;
	IRect local;
	RECT screen = {};
	std::vector<uint32_t> px;
};

struct DesktopWatch {
	HWINEVENTHOOK hooks[2] = {};
	bool windowsChanged = false;
	bool settleScan = false;
	uint64_t lastEventMs = 0;
	uint64_t lastWindowsMs = 0;
	uint64_t lastScanMs = 0;
	std::future<std::vector<ContentScan>> scan;
	bool scanAfterMove = false;
	std::future<std::vector<CopyJob>> copies;
	bool hiddenFromCapture = false;
} s_watch;

constexpr uint64_t WINDOWS_REFRESH_MS = 50; // follow a moving window at 20 Hz
constexpr uint64_t SETTLE_MS = 500;         // rescan content once the windows stop moving
constexpr uint64_t CONTENT_SCAN_MS = 2000;

void CALLBACK OnWindowEvent(HWINEVENTHOOK, DWORD, HWND hwnd, LONG idObject, LONG idChild, DWORD, DWORD)
{
	if (!hwnd || idObject != OBJID_WINDOW || idChild != CHILDID_SELF) return;
	if (GetAncestor(hwnd, GA_ROOT) != hwnd) return;
	s_watch.windowsChanged = true;
	s_watch.settleScan = true;
	s_watch.lastEventMs = NowMs();
}

void StartDesktopWatch()
{
	if (s_watch.hooks[0] || s_watch.hooks[1]) return;
	const bool needed = std::any_of(s_windows.begin(), s_windows.end(), [](HWND hwnd) {
		return WantsPlatforms(reinterpret_cast<HostScreen*>(GetWindowLongPtr(hwnd, GWLP_USERDATA)));
	});
	if (!needed) return;
	constexpr DWORD flags = WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS;
	s_watch.hooks[0] = SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_MINIMIZEEND, NULL, OnWindowEvent, 0, 0, flags);
	s_watch.hooks[1] = SetWinEventHook(EVENT_OBJECT_DESTROY, EVENT_OBJECT_LOCATIONCHANGE, NULL, OnWindowEvent, 0, 0, flags);
	s_watch.lastScanMs = NowMs();
}

void OpenWindow(const RECT& rect, bool isPrimary)
{
	int gw = 0, gh = 0;
	std::vector<uint8_t> obstacles;
	ContentLines lines;
	std::vector<DesktopPlatform> platforms;
	std::vector<IRect> walls;
	const int mode = isPrimary ? g_ModePrimary : g_ModeSecondary;
	const ScreensaverDef* def = ScreensaverRegistry::GetById(mode);
	if (def && def->IsTransparent()) {
		if (def->id == 45) {
			CaptureDesktopObstacles(rect, gw, gh, obstacles);
		} else if (def->id == WALKERS_ID || def->id == MELT_ID || def->id == SNOW_ID || def->id == FIFTEEN_ID) {
			lines = ScanContent(rect);
			platforms = ComposePlatforms(rect, lines.ledges);
			walls = ComposeWalls(rect, platforms, lines.walls);
		}
	}
	if (HWND hwnd = CreateScreenWindow(rect, isPrimary)) {
		if (auto* data = reinterpret_cast<HostScreen*>(GetWindowLongPtr(hwnd, GWLP_USERDATA))) {
			data->workBottom = VisibleTaskbarTop(rect);
			data->desktopGridW = gw;
			data->desktopGridH = gh;
			data->desktopObstacles = std::move(obstacles);
			data->desktopPlatforms = std::move(platforms);
			data->desktopWalls = std::move(walls);
			data->canCopyDesktop = def && (def->id == WALKERS_ID || def->id == MELT_ID || def->id == FIFTEEN_ID) && def->IsTransparent();
			// The first scan is trusted: nothing has moved yet.
			data->contentLedges = { lines.ledges, lines.ledges };
			data->contentWalls = { lines.walls, lines.walls };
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

	// The monitors moved under the windows: find the walkers' surfaces again.
	s_watch.windowsChanged = true;
	s_watch.settleScan = true;
	s_watch.lastEventMs = NowMs();
	StartDesktopWatch();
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
	StartDesktopWatch();
	// Take the keyboard, so keys reach the saver (and quit it) instead of the app underneath.
	for (HWND hwnd : s_windows) {
		const auto* data = reinterpret_cast<HostScreen*>(GetWindowLongPtr(hwnd, GWLP_USERDATA));
		if (data && data->isPrimary) {
			SetForegroundWindow(hwnd);
			break;
		}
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

void RefreshDesktopPlatforms()
{
	if (!s_watch.hooks[0] && !s_watch.hooks[1]) return;
	const uint64_t now = NowMs();

	// Gives a window its surfaces again; tells its renderer only when something changed.
	auto publish = [](HWND hwnd, HostScreen* data) {
		RECT rect;
		if (!GetWindowRect(hwnd, &rect)) return;
		std::vector<DesktopPlatform> platforms = ComposePlatforms(rect, data->contentLedges.kept);
		std::vector<IRect> walls = ComposeWalls(rect, platforms, data->contentWalls.kept);
		data->workBottom = VisibleTaskbarTop(rect);
		if (platforms != data->desktopPlatforms || walls != data->desktopWalls) {
			data->desktopPlatforms = std::move(platforms);
			data->desktopWalls = std::move(walls);
			++data->desktopPlatformsVersion;
		}
	};
	auto walkersScreen = [](HWND hwnd) {
		auto* data = reinterpret_cast<HostScreen*>(GetWindowLongPtr(hwnd, GWLP_USERDATA));
		return WantsPlatforms(data) ? data : nullptr;
	};

	// Screen copies include layered windows: the walkers' windows are hidden from capture
	// (they stay on screen) while any scan or copy is running.
	auto hideFromCapture = [&](bool hide) {
		if (hide == s_watch.hiddenFromCapture) return;
		for (HWND hwnd : s_windows) {
			if (walkersScreen(hwnd)) SetWindowDisplayAffinity(hwnd, hide ? WDA_EXCLUDEFROMCAPTURE : WDA_NONE);
		}
		s_watch.hiddenFromCapture = hide;
	};

	if (s_watch.copies.valid() && s_watch.copies.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
		for (CopyJob& job : s_watch.copies.get()) {
			HostScreen* data = IsWindow(job.hwnd) ? walkersScreen(job.hwnd) : nullptr;
			if (data && !job.px.empty()) data->desktopCopies.push_back({ job.local, std::move(job.px) });
		}
	}
	if (!s_watch.copies.valid()) {
		std::vector<CopyJob> jobs;
		for (HWND hwnd : s_windows) {
			HostScreen* data = walkersScreen(hwnd);
			RECT win;
			if (!data || data->desktopCopyRequests.empty() || !GetWindowRect(hwnd, &win)) continue;
			for (const IRect& r : data->desktopCopyRequests) {
				CopyJob job;
				job.hwnd = hwnd;
				job.local = r;
				job.screen = { win.left + r.left, win.top + r.top, win.left + r.right, win.top + r.bottom };
				jobs.push_back(std::move(job));
			}
			data->desktopCopyRequests.clear();
		}
		if (!jobs.empty()) {
			hideFromCapture(true);
			s_watch.copies = std::async(std::launch::async, [jobs = std::move(jobs)]() mutable {
				for (CopyJob& job : jobs) job.px = CopyScreen(job.screen);
				return std::move(jobs);
			});
		}
	}

	bool published = false;
	if (s_watch.scan.valid() && s_watch.scan.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
		for (ContentScan& result : s_watch.scan.get()) {
			HostScreen* data = IsWindow(result.hwnd) ? walkersScreen(result.hwnd) : nullptr;
			if (!data) continue;
			UpdateStableLines(data->contentLedges, std::move(result.lines.ledges), s_watch.scanAfterMove, SameLedge);
			UpdateStableLines(data->contentWalls, std::move(result.lines.walls), s_watch.scanAfterMove, SameWall);
			publish(result.hwnd, data);
		}
		published = true;
	}

	const bool settled = s_watch.settleScan && now - s_watch.lastEventMs >= SETTLE_MS;
	if (!s_watch.scan.valid() && (settled || now - s_watch.lastScanMs >= CONTENT_SCAN_MS)) {
		std::vector<ContentScan> jobs;
		for (HWND hwnd : s_windows) {
			ContentScan job;
			job.hwnd = hwnd;
			if (walkersScreen(hwnd) && GetWindowRect(hwnd, &job.rect)) jobs.push_back(std::move(job));
		}
		hideFromCapture(true);
		s_watch.scanAfterMove = settled;
		s_watch.settleScan = false;
		s_watch.lastScanMs = now;
		s_watch.scan = std::async(std::launch::async, [jobs = std::move(jobs)]() mutable {
			for (ContentScan& job : jobs) job.lines = ScanContent(job.rect);
			return std::move(jobs);
		});
	}

	if (s_watch.windowsChanged && now - s_watch.lastWindowsMs >= WINDOWS_REFRESH_MS && !published) {
		for (HWND hwnd : s_windows) {
			if (HostScreen* data = walkersScreen(hwnd)) publish(hwnd, data);
		}
		s_watch.windowsChanged = false;
		s_watch.lastWindowsMs = now;
	}
	if (!s_watch.scan.valid() && !s_watch.copies.valid()) hideFromCapture(false);
}

void StopDesktopWatch()
{
	if (s_watch.scan.valid()) s_watch.scan.wait();
	if (s_watch.copies.valid()) s_watch.copies.wait();
	for (HWINEVENTHOOK& hook : s_watch.hooks) {
		if (hook) UnhookWinEvent(hook);
		hook = NULL;
	}
}
