// Linux backend of SysInfo.h: /proc for CPU, memory and processes; amdgpu sysfs for GPU load.
#include "SysInfo.h"
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <unordered_map>
#include <unistd.h>

namespace {

struct CpuTicks {
    unsigned long long busy = 0, total = 0;
};

std::vector<CpuTicks> ReadCpuTicks() {
    std::vector<CpuTicks> cores;
    std::ifstream in("/proc/stat");
    std::string line;
    while (std::getline(in, line)) {
        if (line.rfind("cpu", 0) != 0) break;
        if (line.size() < 4 || line[3] == ' ') continue;  // the aggregate "cpu " line
        std::istringstream fields(line.substr(line.find(' ')));
        unsigned long long v[8] = {};
        for (auto& x : v) fields >> x;
        CpuTicks t;
        for (auto x : v) t.total += x;
        t.busy = t.total - v[3] - v[4];  // minus idle and iowait
        cores.push_back(t);
    }
    return cores;
}

bool ReadFileNumber(const std::filesystem::path& file, double& value) {
    std::ifstream in(file);
    return static_cast<bool>(in >> value);
}

} // namespace

struct SysSampler::Impl {
    std::vector<CpuTicks> lastCores;
    unsigned long long lastTotal = 0;
    std::unordered_map<int, unsigned long long> lastProcTicks;
    std::string gpuName;
    std::filesystem::path gpuDevice;
    bool gpuSearched = false;

    void ReadMemory(SysReadings& r) {
        std::ifstream in("/proc/meminfo");
        std::string key;
        double kb = 0, total = 0, available = 0;
        std::string unit;
        while (in >> key >> kb) {
            std::getline(in, unit);
            if (key == "MemTotal:") total = kb;
            else if (key == "MemAvailable:") available = kb;
        }
        r.memTotalGB = total / (1024.0 * 1024.0);
        r.memUsedGB = (total - available) / (1024.0 * 1024.0);
    }

    void ReadGpu(SysReadings& r) {
        if (!gpuSearched) {
            gpuSearched = true;
            std::error_code ec;
            for (const auto& card : std::filesystem::directory_iterator("/sys/class/drm", ec)) {
                const auto device = card.path() / "device";
                if (std::filesystem::exists(device / "gpu_busy_percent")) {
                    gpuDevice = device;
                    gpuName = "AMD GPU";
                    break;
                }
            }
        }
        double busy = 0, used = 0, total = 0;
        if (gpuDevice.empty() || !ReadFileNumber(gpuDevice / "gpu_busy_percent", busy)) return;
        r.gpuValid = true;
        r.gpuLoad = busy / 100.0;
        if (ReadFileNumber(gpuDevice / "mem_info_vram_used", used) &&
            ReadFileNumber(gpuDevice / "mem_info_vram_total", total)) {
            r.vramUsedGB = used / (1024.0 * 1024.0 * 1024.0);
            r.vramTotalGB = total / (1024.0 * 1024.0 * 1024.0);
        }
    }

    void ReadProcesses(SysReadings& r, unsigned long long elapsedTotal) {
        const double pageMB = static_cast<double>(sysconf(_SC_PAGESIZE)) / (1024.0 * 1024.0);
        std::unordered_map<int, unsigned long long> ticks;
        std::error_code ec;
        for (const auto& entry : std::filesystem::directory_iterator("/proc", ec)) {
            const std::string pidText = entry.path().filename().string();
            if (pidText.empty() || !std::all_of(pidText.begin(), pidText.end(), ::isdigit)) continue;
            std::ifstream stat(entry.path() / "stat");
            std::string text;
            if (!std::getline(stat, text)) continue;
            const size_t open = text.find('('), close = text.rfind(')');
            if (open == std::string::npos || close == std::string::npos) continue;
            // Fields after the name: state(3) ... utime(14) stime(15) ... rss(24).
            std::istringstream rest(text.substr(close + 2));
            std::string field;
            unsigned long long utime = 0, stime = 0;
            long long rss = 0;
            for (int i = 3; i <= 24 && rest >> field; ++i) {
                if (i == 14) utime = std::stoull(field);
                else if (i == 15) stime = std::stoull(field);
                else if (i == 24) rss = std::stoll(field);
            }
            const int pid = std::stoi(pidText);
            const unsigned long long now = utime + stime;
            ticks[pid] = now;
            const auto prev = lastProcTicks.find(pid);
            SysProcess row;
            row.name = text.substr(open + 1, close - open - 1);
            row.pid = static_cast<unsigned long>(pid);
            row.cpu = (prev != lastProcTicks.end() && elapsedTotal > 0 && now >= prev->second)
                ? 100.0 * static_cast<double>(now - prev->second) / static_cast<double>(elapsedTotal)
                : 0.0;
            row.memMB = static_cast<double>(rss) * pageMB;
            r.processes.push_back(row);
        }
        lastProcTicks = std::move(ticks);
        std::sort(r.processes.begin(), r.processes.end(), [](const SysProcess& a, const SysProcess& b) {
            return a.cpu != b.cpu ? a.cpu > b.cpu : a.memMB > b.memMB;
        });
        if (r.processes.size() > 15) r.processes.resize(15);
    }

    SysReadings Sample(bool withGpu, bool withProcesses) {
        SysReadings r;
        const std::vector<CpuTicks> cores = ReadCpuTicks();
        unsigned long long total = 0, elapsedTotal = 0;
        double busySum = 0;
        for (size_t i = 0; i < cores.size(); ++i) {
            total += cores[i].total;
            double load = 0.0;
            if (i < lastCores.size() && cores[i].total > lastCores[i].total) {
                load = static_cast<double>(cores[i].busy - lastCores[i].busy) /
                       static_cast<double>(cores[i].total - lastCores[i].total);
            }
            load = std::clamp(load, 0.0, 1.0);
            r.cores.push_back(load);
            busySum += load;
        }
        if (!cores.empty()) r.total = busySum / static_cast<double>(cores.size());
        if (lastTotal > 0 && total > lastTotal) elapsedTotal = total - lastTotal;
        lastCores = cores;
        lastTotal = total;

        ReadMemory(r);
        if (withGpu) ReadGpu(r);
        if (withProcesses) ReadProcesses(r, elapsedTotal);
        return r;
    }
};

SysSampler::SysSampler() : impl(std::make_unique<Impl>()) {}
SysSampler::~SysSampler() = default;

SysReadings SysSampler::Sample(bool withGpu, bool withProcesses) {
    return impl->Sample(withGpu, withProcesses);
}

const std::string& SysSampler::GpuName() const {
    return impl->gpuName;
}
