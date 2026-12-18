#include "Host.h"
#include "HostScreen.h"
#include "Resource.h"
#include "Clock.h"
#include "Settings.h"
#include "ScreensaverRegistry.h"
#include "settings/ClockSettings.h"
#include <cstdlib>

namespace {

constexpr int MAX_LOADSTRING = 100;
WCHAR s_title[MAX_LOADSTRING] = L"DualSaver";
WCHAR s_windowClass[MAX_LOADSTRING] = L"DualSaverClass";

HostScreen* ScreenOf(HWND hwnd)
{
	return reinterpret_cast<HostScreen*>(GetWindowLongPtr(hwnd, GWLP_USERDATA));
}

// Sets up the terminal font and timing of a new window; preview windows render on a timer.
void OnCreate(HWND hWnd, HostScreen* data)
{
	data->SetTerminalFont(TerminalFont(data->isPreview ? 10 : g_TextSize));
	if (HDC dc = GetDC(hWnd)) {
		GdiCellSize(dc, data->hFont, data->cachedCharWidth, data->cachedCharHeight);
		ReleaseDC(hWnd, dc);
	}
	data->startTime = NowMs();
	if (data->isPreview) {
		SetTimer(hWnd, 1, 33, NULL);
	}
}

LRESULT CALLBACK WndProc(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam)
{
	static POINT initialMousePos;
	static bool mouseInitialized = false;

	HostScreen* data = ScreenOf(hWnd);

	switch (message)
	{
	case WM_NCCREATE:
	{
		auto* cs = reinterpret_cast<CREATESTRUCT*>(lParam);
		HostScreen* newData = new HostScreen();
		newData->isPrimary = cs->lpCreateParams != nullptr;
		newData->isPreview = (cs->style & WS_CHILD) != 0;
		SetWindowLongPtr(hWnd, GWLP_USERDATA, (LONG_PTR)newData);
		return DefWindowProc(hWnd, message, wParam, lParam);
	}
	case WM_CREATE:
		if (data) OnCreate(hWnd, data);
		break;
	case WM_TIMER:
		RenderFrames({ hWnd });
		break;
	case WM_PAINT:
		if (data) {
			RECT rect;
			GetClientRect(hWnd, &rect);
			if (!data->back.Matches(rect.right - rect.left, rect.bottom - rect.top)) {
				RenderFrames({ hWnd });
			}
		}
		PresentWindow(hWnd, data);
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
		[[fallthrough]];
	case WM_SYSKEYDOWN: // Alt and F10: quit before Alt+Tab can switch away
	case WM_LBUTTONDOWN:
	case WM_RBUTTONDOWN:
		if (data && !data->isPreview) PostQuitMessage(0);
		break;
	case WM_ACTIVATEAPP:
		// Another app took the keyboard (Win+Tab, Win key, a notification): the saver would
		// keep covering the screen while keys went to that app, so it quits instead.
		if (!wParam && data && !data->isPreview) PostQuitMessage(0);
		break;
	case WM_DISPLAYCHANGE:
		if (data && !data->isPreview) RequestMonitorReconcile();
		break;
	case WM_DESTROY:
	{
		const bool quit = ForgetMonitorWindow(hWnd);
		delete data;
		SetWindowLongPtr(hWnd, GWLP_USERDATA, 0);
		if (quit) PostQuitMessage(0);
		break;
	}
	default:
		return DefWindowProc(hWnd, message, wParam, lParam);
	}
	return 0;
}

} // namespace

void RegisterScreenWindowClass(HINSTANCE instance)
{
	LoadStringW(instance, IDS_APP_TITLE, s_title, MAX_LOADSTRING);
	LoadStringW(instance, IDC_DUALSCREENSAVER, s_windowClass, MAX_LOADSTRING);

	WNDCLASSEXW wcex = { sizeof(WNDCLASSEX) };
	wcex.style = CS_HREDRAW | CS_VREDRAW;
	wcex.lpfnWndProc = WndProc;
	wcex.hInstance = instance;
	wcex.hIcon = LoadIcon(instance, MAKEINTRESOURCE(IDI_DUALSCREENSAVER));
	wcex.hCursor = LoadCursor(nullptr, IDC_ARROW);
	wcex.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
	wcex.lpszClassName = s_windowClass;
	wcex.hIconSm = LoadIcon(instance, MAKEINTRESOURCE(IDI_SMALL));
	RegisterClassExW(&wcex);
}

HWND CreateScreenWindow(const RECT& rect, bool isPrimary, HWND parent)
{
	const DWORD style = parent ? (WS_CHILD | WS_VISIBLE) : (WS_POPUP | WS_VISIBLE);
	DWORD exStyle = parent ? 0 : (WS_EX_TOPMOST | WS_EX_TOOLWINDOW);
	if (!parent) {
		const int mode = isPrimary ? g_ModePrimary : g_ModeSecondary;
		const ScreensaverDef* def = ScreensaverRegistry::GetById(mode);
		if (def && def->IsTransparent()) {
			exStyle |= WS_EX_LAYERED;
		}
	}
	return CreateWindowExW(exStyle, s_windowClass, s_title, style,
		rect.left, rect.top, rect.right - rect.left, rect.bottom - rect.top,
		parent, nullptr, hInst, isPrimary ? reinterpret_cast<LPVOID>(1) : nullptr);
}
