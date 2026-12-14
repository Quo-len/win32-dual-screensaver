#include "Clock.h"
#include <atomic>

#ifdef _WIN32
#include <windows.h>
#else
#include <chrono>
#include <ctime>
#endif

namespace {
std::atomic<bool> g_testClock{ false };
std::atomic<uint64_t> g_testNow{ 0 };
}

uint64_t NowMs() {
    if (g_testClock.load(std::memory_order_relaxed)) return g_testNow.load(std::memory_order_relaxed);
#ifdef _WIN32
    return GetTickCount64();
#else
    using namespace std::chrono;
    return static_cast<uint64_t>(duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
#endif
}

LocalTime NowLocal() {
    LocalTime t{};
#ifdef _WIN32
    SYSTEMTIME st;
    GetLocalTime(&st);
    t = { st.wYear, st.wMonth, st.wDay, st.wDayOfWeek, st.wHour, st.wMinute, st.wSecond, st.wMilliseconds };
#else
    using namespace std::chrono;
    const auto now = system_clock::now();
    const std::time_t secs = system_clock::to_time_t(now);
    std::tm tm{};
    localtime_r(&secs, &tm);
    t = { tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_wday, tm.tm_hour, tm.tm_min, tm.tm_sec,
          static_cast<int>(duration_cast<milliseconds>(now.time_since_epoch()).count() % 1000) };
#endif
    return t;
}

int CatchUpSteps(uint64_t& lastTick) {
    const uint64_t now = NowMs();
    uint64_t elapsed = now - lastTick;
    if (elapsed > 200) elapsed = 200;
    lastTick = now;
    const int steps = static_cast<int>(elapsed / 16);
    return steps < 1 ? 1 : (steps > 4 ? 4 : steps);
}

void SetTestClock(bool enabled, uint64_t ms) {
    g_testNow.store(ms, std::memory_order_relaxed);
    g_testClock.store(enabled, std::memory_order_relaxed);
}
