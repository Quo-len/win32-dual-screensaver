#pragma once
#include <string>

// Renders every saver at 1280x720 with a fixed clock and seed, and compares (or with `update`
// rewrites) the frame hashes in `file`. Mismatching frames are saved to golden_diff/. Returns 0 on a match.
int RunGolden(const std::string& file, bool update);

// Times every saver at width x height and writes benchmark_report.txt.
int RunBenchmark(int width, int height, int warmupFrames, int benchFrames);
