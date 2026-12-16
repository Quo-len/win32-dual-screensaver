#include "Host.h"
#include "HostScreen.h"
#include "Settings.h"
#include "ScreensaverRegistry.h"
#include "utils/PixelCanvas.h"
#include "Clock.h"
#include "Random.h"
#include <array>
#include <ctime>

#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002
#endif

namespace {

// Watches the keyboard while another app has it: a saver that could not take the keyboard
// (Windows refused to bring it forward) still quits on the first key pressed after it started.
// While the saver has the keyboard its window gets the keys, so the sweep is skipped. Keys
// already down at start (the Enter that launched it) count only once released and pressed
// again; F5 is left to the window, which toggles the HUD with it.
class KeyWatch {
public:
	KeyWatch()
	{
		for (int vk = FIRST_KEY; vk < 256; ++vk) held_[vk] = (GetAsyncKeyState(vk) & 0x8000) != 0;
	}

	bool AnyNewPress()
	{
		DWORD owner = 0;
		if (HWND fg = GetForegroundWindow()) GetWindowThreadProcessId(fg, &owner);
		if (owner == GetCurrentProcessId()) return false;
		for (int vk = FIRST_KEY; vk < 256; ++vk) {
			const bool down = (GetAsyncKeyState(vk) & 0x8000) != 0;
			if (down && !held_[vk] && vk != VK_F5) return true;
			held_[vk] = down;
		}
		return false;
	}

private:
	static constexpr int FIRST_KEY = VK_BACK; // below it are the mouse buttons
	std::array<bool, 256> held_ = {};
};

LONGLONG GetQpf()
{
	static LONGLONG s_qpf = []() {
		LARGE_INTEGER f;
		QueryPerformanceFrequency(&f);
		return f.QuadPart > 0 ? f.QuadPart : 1;
	}();
	return s_qpf;
}

LONGLONG QpcNow()
{
	LARGE_INTEGER now;
	QueryPerformanceCounter(&now);
	return now.QuadPart;
}

struct FrameJob {
	HWND hwnd = NULL;
	HostScreen* data = nullptr;
	const ScreensaverDef* def = nullptr;
	int mode = 0;
	RECT rect = { 0, 0, 0, 0 };
	bool showHud = false;
};

// Main thread: makes sure the window has a back buffer of the right size and fills in the job.
bool PrepareFrame(HWND hwnd, FrameJob& job)
{
	auto* data = reinterpret_cast<HostScreen*>(GetWindowLongPtr(hwnd, GWLP_USERDATA));
	if (!data) return false;

	RECT rect;
	GetClientRect(hwnd, &rect);
	const int width = rect.right - rect.left;
	const int height = rect.bottom - rect.top;
	if (width <= 0 || height <= 0) return false;

	if (!data->back.Matches(width, height)) {
		HDC hdc = GetDC(hwnd);
		data->back.Ensure(hdc, width, height);
		ReleaseDC(hwnd, hdc);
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

// Any thread: renders one frame into the window's back buffer. Touches only the job's HostScreen.
void RenderFrame(const FrameJob& job)
{
	HostScreen* data = job.data;
	HDC memDC = data->back.dc;
	int savedDC = SaveDC(memDC);
	const Frame frame = FrameFromDC(memDC);

	if (!job.def || !job.def->skipsClear) {
		ClearFrame(frame, ToIRect(job.rect));
	}
	SetBkMode(memDC, OPAQUE);
	SetBkColor(memDC, RGB(0, 0, 0));

	RenderContext ctx;
	ctx.data = data;
	ctx.width = job.rect.right - job.rect.left;
	ctx.height = job.rect.bottom - job.rect.top;
	ctx.frame = frame;
	ctx.SetCell(data->cachedCharWidth, data->cachedCharHeight);

	const LONGLONG qpf = GetQpf();
	const LONGLONG start = QpcNow();
	ctx.deltaTime = data->lastFrameQpc != 0 ? FrameDelta(static_cast<double>(start - data->lastFrameQpc) / qpf) : 0.033f;
	data->lastFrameQpc = start;
	ctx.totalTime = (double)(NowMs() - data->startTime) / 1000.0;
	ctx.frameIndex = data->frameCounter;

	data->BeginFrameDamage();
	if (job.def && job.def->render) {
		job.def->render(ctx);
	}
	if (!data->isPreview) ScreensaverRegistry::KeyOptionalTransparency(job.def, frame, *data);

	double frameMs = (double)(QpcNow() - start) * 1000.0 / (double)qpf;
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

// Sets the alpha byte to 0xFF in the F5 HUD box so GDI text/shapes stay visible on layered windows.
void OpaqueHudAlpha(const Frame& frame, int width)
{
	if (!frame.px) return;
	const int x0 = (std::max)(0, width - 330);
	const int x1 = (std::min)(frame.width, width - 20);
	const int y0 = (std::max)(0, 20);
	const int y1 = (std::min)(frame.height, 178);
	for (int y = y0; y < y1; ++y) {
		uint32_t* row = frame.Row(y);
		for (int x = x0; x < x1; ++x) {
			row[x] |= 0xFF000000u;
		}
	}
}

// Main thread: draws the HUD and asks Windows to repaint the parts of the window that changed.
void FinishFrame(const FrameJob& job)
{
	HostScreen* data = job.data;
	if (data->fullRedraw) data->dirtyAll = true;
	data->fullRedraw = false;

	const int width = job.rect.right - job.rect.left;
	const int height = job.rect.bottom - job.rect.top;
	const bool isLayered = job.def && job.def->IsTransparent() && !data->isPreview;

	if (job.showHud) {
		int savedDC = SaveDC(data->back.dc);
		DrawDebugHUD(data->back.dc, data, width, height, job.mode);
		RestoreDC(data->back.dc, savedDC);
		GdiFlush();
		if (isLayered) {
			OpaqueHudAlpha(FrameFromDC(data->back.dc), width);
		}
		data->dirtyAll = true;
	}
	data->hudShown = job.showHud;

	if (isLayered) {
		// The system keeps the layered window's last image, so only the changed part is sent.
		IRect changed = { 0, 0, width, height };
		if (!data->dirtyAll) {
			IRect u = {};
			for (const IRect& d : data->dirtyRects) u = UnionRects(u, d);
			changed = IntersectRects(u, changed);
			if (changed.Empty()) return;
		}
		RECT wndRect;
		GetWindowRect(job.hwnd, &wndRect);
		POINT ptDst = { wndRect.left, wndRect.top };
		SIZE size = { width, height };
		POINT ptSrc = { 0, 0 };
		BLENDFUNCTION blend = { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
		const RECT dirty = ToRECT(changed);
		HDC hdcScreen = GetDC(NULL);
		UPDATELAYEREDWINDOWINFO info = { sizeof(info), hdcScreen, &ptDst, &size, data->back.dc, &ptSrc, 0, &blend,
			ULW_ALPHA, &dirty };
		UpdateLayeredWindowIndirect(job.hwnd, &info);
		ReleaseDC(NULL, hdcScreen);
		return;
	}

	if (data->dirtyAll) {
		InvalidateRect(job.hwnd, NULL, FALSE);
	} else {
		for (const IRect& d : data->dirtyRects) {
			const RECT r = ToRECT(d);
			InvalidateRect(job.hwnd, &r, FALSE);
		}
	}
}

void CALLBACK RenderFrameWork(PTP_CALLBACK_INSTANCE, PVOID context, PTP_WORK)
{
	// Rand() keeps its state per thread; seed each pool thread so monitors don't share a sequence.
	thread_local bool seeded = false;
	if (!seeded) {
		SeedRand(static_cast<unsigned int>(time(NULL)) ^ (GetCurrentThreadId() * 2654435761u));
		seeded = true;
	}
	RenderFrame(*static_cast<const FrameJob*>(context));
}

} // namespace

// Renders a frame for every window. With several monitors each one renders on its own
// thread-pool thread while the main thread renders the first, so a slow saver on one screen
// doesn't hold back the others. A single window renders inline with no threading at all.
void RenderFrames(const std::vector<HWND>& windows)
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

void PresentWindow(HWND hWnd, HostScreen* data)
{
	HRGN updateRgn = CreateRectRgn(0, 0, 0, 0);
	const int rgnKind = updateRgn ? GetUpdateRgn(hWnd, updateRgn, FALSE) : ERROR;

	PAINTSTRUCT ps;
	HDC hdc = BeginPaint(hWnd, &ps);
	if (data && data->back.dc) {
		auto blit = [&](const RECT& r) {
			BitBlt(hdc, r.left, r.top, r.right - r.left, r.bottom - r.top, data->back.dc, r.left, r.top, SRCCOPY);
		};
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
			for (DWORD i = 0; i < rd->rdh.nCount; ++i) blit(rects[i]);
		} else {
			blit(ps.rcPaint);
		}
	}
	EndPaint(hWnd, &ps);
	if (updateRgn) DeleteObject(updateRgn);
}

int RunFrameLoop()
{
	HANDLE hTimer = CreateWaitableTimerExW(NULL, NULL, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
	if (!hTimer) {
		hTimer = CreateWaitableTimerW(NULL, FALSE, NULL);
	}

	const LONGLONG qpf = GetQpf();
	const LONGLONG frameTicks = qpf / 30;
	LONGLONG nextTickQpc = QpcNow() + frameTicks;

	// Layered transparent windows let mouse events pass through alpha==0 pixels, so poll cursor
	// movement and button clicks globally when any monitor window is layered.
	bool hasLayered = false;
	for (HWND hwnd : MonitorWindows()) {
		if (GetWindowLongPtr(hwnd, GWL_EXSTYLE) & WS_EX_LAYERED) {
			hasLayered = true;
			break;
		}
	}
	POINT initialCursor = {};
	bool cursorInitialized = false;
	if (hasLayered && GetCursorPos(&initialCursor)) {
		cursorInitialized = true;
	}

	KeyWatch keys;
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

		if (hasLayered) {
			POINT cur = {};
			if (cursorInitialized && GetCursorPos(&cur)) {
				if (abs(cur.x - initialCursor.x) > 5 || abs(cur.y - initialCursor.y) > 5) {
					PostQuitMessage(0);
					continue;
				}
			}
			if ((GetAsyncKeyState(VK_LBUTTON) & 0x8000) || (GetAsyncKeyState(VK_RBUTTON) & 0x8000)) {
				PostQuitMessage(0);
				continue;
			}
		}

		if (keys.AnyNewPress()) {
			PostQuitMessage(0);
			continue;
		}

		ReconcileMonitorsIfRequested();

		LONGLONG now = QpcNow();
		if (now >= nextTickQpc) {
			// After a long stall, start counting again instead of rendering a burst of frames.
			nextTickQpc = (now - nextTickQpc > frameTicks * 3) ? now + frameTicks : nextTickQpc + frameTicks;
			RefreshDesktopPlatforms();
			RenderFrames(MonitorWindows());
		}

		LONGLONG remainingQpc = nextTickQpc - QpcNow();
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

	StopDesktopWatch();
	if (hTimer) CloseHandle(hTimer);
	return (int)msg.wParam;
}
