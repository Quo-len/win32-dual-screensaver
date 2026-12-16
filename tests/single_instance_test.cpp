#include <windows.h>
#include <cstdio>
#include <string>

int wmain(int argc, wchar_t** argv)
{
    if (argc < 2) {
        std::fprintf(stderr, "usage: single_instance_test <path-to-DualScreenSaver.exe>\n");
        return 2;
    }

    // Hold the same named mutex as a running screensaver instance.
    HANDLE mutex = CreateMutexW(nullptr, FALSE, L"Local\\DualSaverInstanceMutex");
    if (!mutex) {
        std::fprintf(stderr, "CreateMutexW failed (%lu)\n", GetLastError());
        return 1;
    }
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        std::fprintf(stderr, "DualSaverInstanceMutex already held before test started\n");
        CloseHandle(mutex);
        return 1;
    }

    std::wstring cmd = L"\"";
    cmd += argv[1];
    cmd += L"\" /s";

    STARTUPINFOW si = { sizeof(si) };
    PROCESS_INFORMATION pi = {};
    if (!CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {
        std::fprintf(stderr, "CreateProcessW failed (%lu)\n", GetLastError());
        CloseHandle(mutex);
        return 1;
    }

    const DWORD wait = WaitForSingleObject(pi.hProcess, 3000);
    DWORD exitCode = 1;
    if (wait == WAIT_OBJECT_0) {
        GetExitCodeProcess(pi.hProcess, &exitCode);
    } else {
        std::fprintf(stderr, "Second instance did not exit while mutex was held (wait=%lu)\n", wait);
        TerminateProcess(pi.hProcess, 1);
    }

    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    CloseHandle(mutex);

    if (wait != WAIT_OBJECT_0 || exitCode != 0) {
        std::fprintf(stderr, "Unexpected child exit code %lu\n", exitCode);
        return 1;
    }
    return 0;
}
