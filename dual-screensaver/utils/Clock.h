#pragma once
#include <cstdint>

// Milliseconds since an arbitrary start, like GetTickCount64. Tests freeze it with
// SetTestClock so every frame depends only on its frame number.
uint64_t NowMs();
inline uint32_t NowMs32() { return static_cast<uint32_t>(NowMs()); }

// While enabled, NowMs returns `ms` until the next call.
void SetTestClock(bool enabled, uint64_t ms = 0);
