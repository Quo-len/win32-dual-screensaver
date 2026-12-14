#include "SysInfo.h"
#include <algorithm>

void SetCoreLoads(SysReadings& r, const std::vector<CpuTicks>& now, const std::vector<CpuTicks>& prev) {
    double busySum = 0;
    for (size_t i = 0; i < now.size(); ++i) {
        double load = 0.0;
        if (i < prev.size() && now[i].total > prev[i].total) {
            load = static_cast<double>(now[i].busy - prev[i].busy) /
                   static_cast<double>(now[i].total - prev[i].total);
        }
        load = std::clamp(load, 0.0, 1.0);
        r.cores.push_back(load);
        busySum += load;
    }
    if (!now.empty()) r.total = busySum / static_cast<double>(now.size());
}

void KeepBusiestProcesses(std::vector<SysProcess>& processes) {
    std::sort(processes.begin(), processes.end(), [](const SysProcess& a, const SysProcess& b) {
        return a.cpu != b.cpu ? a.cpu > b.cpu : a.memMB > b.memMB;
    });
    if (processes.size() > 15) processes.resize(15);
}
