#pragma once
#include <cstdint>

// Milliseconds since an arbitrary start, like GetTickCount64. Tests freeze it with
// SetTestClock so every frame depends only on its frame number.
uint64_t NowMs();
inline uint32_t NowMs32() { return static_cast<uint32_t>(NowMs()); }

// Seconds since the previous frame as a renderer's deltaTime, clamped to 1-200 ms so a stall
// (window drag, sleep) doesn't make simulations jump.
inline float FrameDelta(double seconds) {
    const float dt = static_cast<float>(seconds);
    return dt < 0.001f ? 0.001f : (dt > 0.2f ? 0.2f : dt);
}

// How many fixed 16 ms simulation steps a frame runs, 1 to 4, for the time since lastTick
// (capped at 200 ms); moves lastTick to now.
int CatchUpSteps(uint64_t& lastTick);

// Wall-clock local time, like Win32 GetLocalTime.
struct LocalTime {
    int year, month, day;   // month 1-12
    int dayOfWeek;          // 0 = Sunday
    int hour, minute, second, milliseconds;
};
LocalTime NowLocal();

// While enabled, NowMs returns `ms` until the next call.
void SetTestClock(bool enabled, uint64_t ms = 0);
