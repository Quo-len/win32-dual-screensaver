#pragma once
#include <cstdint>
#include <functional>
#include <string>

// Renders every saver at 1280x720 with a fixed clock and seed, and compares (or with `update`
// rewrites) the frame hashes in `file`. Mismatching frames are saved to golden_diff/. Returns 0 on a match.
int RunGolden(const std::string& file, bool update);

// Shows a benchmark frame (`pixels` is width x height) with a caption; returns false to stop the run.
using BenchmarkView = std::function<bool(const uint32_t* pixels, int width, int height, const std::string& caption)>;

// Times every saver at width x height and writes benchmark_report.txt. With a `view`, every
// frame is also shown; showing is not part of the timing.
int RunBenchmark(int width, int height, int warmupFrames, int benchFrames, const BenchmarkView& view = {});
