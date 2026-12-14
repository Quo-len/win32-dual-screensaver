#pragma once
#include <memory>
#include <string>
#include <vector>

struct SysProcess {
    std::string name;
    unsigned long pid = 0;
    double cpu = 0.0;    // percent of the whole machine
    double memMB = 0.0;
};

struct SysReadings {
    std::vector<double> cores;  // 0..1
    double total = 0.0;
    double memUsedGB = 0.0, memTotalGB = 0.0;
    bool gpuValid = false;      // false where the platform cannot report GPU load
    double gpuLoad = 0.0;       // 0..1
    double vramUsedGB = 0.0, vramTotalGB = 0.0;
    std::vector<SysProcess> processes;  // busiest first, at most 15
};

// CPU time used so far and resident memory of this process.
struct ProcessUsage {
    double cpuSeconds = 0.0;
    double ramMB = 0.0;
};

ProcessUsage ReadProcessUsage();

// For the backends. Cumulative busy and total CPU ticks of one core.
struct CpuTicks {
    unsigned long long busy = 0, total = 0;
};
// Sets r.cores to each core's load between two readings and r.total to their mean.
void SetCoreLoads(SysReadings& r, const std::vector<CpuTicks>& now, const std::vector<CpuTicks>& prev);
// Sorts processes busiest first (then by memory) and keeps the first 15.
void KeepBusiestProcesses(std::vector<SysProcess>& processes);
// CPU seconds this process has used, user plus system (POSIX backends).
double OwnCpuSeconds();

// Reads CPU, memory, GPU and process figures. Usage figures compare against the previous
// call, so the first reading reports zero load.
class SysSampler {
public:
    SysSampler();
    ~SysSampler();
    SysSampler(const SysSampler&) = delete;
    SysSampler& operator=(const SysSampler&) = delete;

    SysReadings Sample(bool withGpu, bool withProcesses);
    // Name of the first GPU, once a sample with GPU figures has been taken.
    const std::string& GpuName() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};
