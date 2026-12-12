#include "Host.h"
#include "HostScreen.h"
#include <algorithm>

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

void OpenWindow(const RECT& rect, bool isPrimary)
{
	if (HWND hwnd = CreateScreenWindow(rect, isPrimary)) s_windows.push_back(hwnd);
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
