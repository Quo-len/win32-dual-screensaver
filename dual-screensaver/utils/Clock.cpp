#include "Clock.h"
#include <atomic>

#ifdef _WIN32
#include <windows.h>
#else
#include <chrono>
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

void SetTestClock(bool enabled, uint64_t ms) {
    g_testNow.store(ms, std::memory_order_relaxed);
    g_testClock.store(enabled, std::memory_order_relaxed);
}
