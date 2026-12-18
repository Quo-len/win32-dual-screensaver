#pragma once

#include <windows.h>
#include <string>

// `transparent` runs only the savers with a Transparent setting, timing each frame together with
// the keying a see-through window adds, and reports the share of the screen each frame changes.
int RunBenchmark(int width = 1920, int height = 1080, int warmupFrames = 25, int benchFrames = 75, bool visual = false,
	bool transparent = false);

// Renders every saver with a fixed seed and clock and compares frame hashes with `file`
// (writes them instead when `update`). Returns 0 when everything matches.
int RunGolden(const std::wstring& file, bool update);
