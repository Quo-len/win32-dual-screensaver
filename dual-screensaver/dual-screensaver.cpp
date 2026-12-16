// Win32 entry point: reads the command line, then runs the settings window, the benchmark,
// the golden-frame check, the Control Panel preview or the fullscreen saver (see host/).
#include "framework.h"
#include "host/Host.h"
#include "ConfigUI.h"
#include "Settings.h"
#include "ScreensaverRegistry.h"
#include "Benchmark.h"
#include "Random.h"
#include <cwchar>
#include <ctime>
#include <initializer_list>
#include <shellapi.h>
#pragma comment(lib, "shell32.lib")

HINSTANCE hInst;
bool g_ShowDebugHUD = false;

namespace {

// True when the command line contains any of `names` (a substring match, like the switches
// Windows and users have always passed: /s, /c, /p 1234, --benchmark 4k).
bool HasArg(const wchar_t* cmdLine, std::initializer_list<const wchar_t*> names)
{
	for (const wchar_t* name : names) {
		if (wcsstr(cmdLine, name)) return true;
	}
	return false;
}

int RunGoldenFromArgs()
{
	int argc = 0;
	LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
	std::wstring file = L"golden.txt";
	bool update = false;
	for (int i = 1; i < argc; ++i) {
		if (wcscmp(argv[i], L"--golden") == 0 && i + 1 < argc && argv[i + 1][0] != L'-') file = argv[++i];
		else if (wcscmp(argv[i], L"--update") == 0) update = true;
	}
	LocalFree(static_cast<HLOCAL>(argv));
	return RunGolden(file, update);
}

int RunBenchmarkFromArgs(const wchar_t* cmdLine)
{
	int width = 1920;
	int height = 1080;
	if (HasArg(cmdLine, { L"4k", L"4K", L"2160", L"3840" })) {
		width = 3840;
		height = 2160;
	}
	else if (HasArg(cmdLine, { L"720" })) {
		width = 1280;
		height = 720;
	}
	const bool visual = HasArg(cmdLine, { L"visual", L"show", L"gui", L"window" });
	const bool transparent = HasArg(cmdLine, { L"transparent" });
	return RunBenchmark(width, height, 25, 75, visual, transparent);
}

// "DualScreenSaver matrix" shows one saver on every display and "DualScreenSaver matrix fire"
// one per display; the first two arguments that are not switches are taken as saver names.
void ApplyModeArgs(const wchar_t* cmdLine)
{
	std::wstring copy = cmdLine;
	wchar_t* context = nullptr;
	int ids[2] = { -1, -1 };
	int names = 0;
	for (wchar_t* token = wcstok_s(copy.data(), L" \t", &context); token && names < 2;
		token = wcstok_s(nullptr, L" \t", &context)) {
		if (token[0] == L'/' || token[0] == L'-') continue;
		const ScreensaverDef* def = ScreensaverRegistry::FindByAlias(token);
		ids[names++] = def ? def->id : -1;
	}
	if (names == 0 || ids[0] < 0 || (names == 2 && ids[1] < 0)) return;
	g_ModePrimary = ids[0];
	g_ModeSecondary = names == 2 ? ids[1] : ids[0];
	g_RandomMode = 0;
}

// The Control Panel preview: a child window of the given parent, until the parent closes.
int RunPreview(const wchar_t* cmdLine)
{
	const wchar_t* space = wcschr(cmdLine, L' ');
	if (!space) return 0;
	HWND parent = reinterpret_cast<HWND>(_wcstoui64(space + 1, NULL, 10));
	RECT rc;
	GetClientRect(parent, &rc);
	CreateScreenWindow(rc, true, parent);

	MSG msg;
	while (GetMessage(&msg, nullptr, 0, 0)) {
		TranslateMessage(&msg);
		DispatchMessage(&msg);
	}
	return 0;
}

} // namespace

int APIENTRY wWinMain(_In_ HINSTANCE hInstance, _In_opt_ HINSTANCE, _In_ LPWSTR lpCmdLine, _In_ int)
{
	hInst = hInstance;
	SeedRand((unsigned int)time(NULL));

	// Golden frames use the built-in defaults, never this machine's saved settings.
	if (HasArg(lpCmdLine, { L"--golden" })) return RunGoldenFromArgs();
	LoadSettings();

	if (HasArg(lpCmdLine, { L"/benchmark", L"--benchmark", L"/bench", L"-bench" })) return RunBenchmarkFromArgs(lpCmdLine);
	if (HasArg(lpCmdLine, { L"/debug", L"--debug", L"-debug" })) g_ShowDebugHUD = true;
	const bool force4K = HasArg(lpCmdLine, { L"/4k", L"--4k", L"-4k", L" 4k" });

	ApplyModeArgs(lpCmdLine);

	if (HasArg(lpCmdLine, { L"/pool", L"/POOL", L"/c", L"/C" })) {
		ShowSettingsWindow(hInstance);
		return 0;
	}

	PickRandomModes();
	RegisterScreenWindowClass(hInstance);

	if (HasArg(lpCmdLine, { L"/p", L"/P" })) return RunPreview(lpCmdLine);

	// Prevent Task Scheduler idle re-triggers from stacking a second fullscreen instance.
	HANDLE instanceMutex = CreateMutexW(NULL, FALSE, L"Local\\DualSaverInstanceMutex");
	if (instanceMutex && GetLastError() == ERROR_ALREADY_EXISTS) {
		CloseHandle(instanceMutex);
		return 0;
	}

	CreateMonitorWindows(force4K);
	const int exitCode = RunFrameLoop();
	if (instanceMutex) CloseHandle(instanceMutex);
	return exitCode;
}
