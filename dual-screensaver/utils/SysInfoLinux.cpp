// Linux backend of SysInfo.h: /proc for CPU, memory and processes. GPU load comes from the
// amdgpu sysfs counters, NVIDIA's NVML library (loaded at run time, so there is no build or
// package dependency on it), or for Intel from the share of time the GPU was not idle (RC6).
#include "SysInfo.h"
#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <unordered_map>
#include <dlfcn.h>
#include <sys/resource.h>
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

// The parts of NVIDIA's NVML API used here (nvml.h), resolved from libnvidia-ml.so.1.
class Nvml {
public:
    ~Nvml() {
        if (shutdown) shutdown();
        if (lib) dlclose(lib);
    }

    // Opens the first GPU; false without the NVIDIA driver.
    bool Open(std::string& name) {
        lib = dlopen("libnvidia-ml.so.1", RTLD_LAZY | RTLD_LOCAL);
        if (!lib) return false;
        const auto init = reinterpret_cast<int (*)()>(dlsym(lib, "nvmlInit_v2"));
        const auto byIndex = reinterpret_cast<int (*)(unsigned, Device*)>(dlsym(lib, "nvmlDeviceGetHandleByIndex_v2"));
        const auto getName = reinterpret_cast<int (*)(Device, char*, unsigned)>(dlsym(lib, "nvmlDeviceGetName"));
        utilization = reinterpret_cast<int (*)(Device, Utilization*)>(dlsym(lib, "nvmlDeviceGetUtilizationRates"));
        memory = reinterpret_cast<int (*)(Device, Memory*)>(dlsym(lib, "nvmlDeviceGetMemoryInfo"));
        if (!init || !byIndex || !getName || !utilization || !memory || init() != 0) return false;
        shutdown = reinterpret_cast<int (*)()>(dlsym(lib, "nvmlShutdown"));
        if (byIndex(0, &device) != 0) return false;
        char text[96] = {};
        name = getName(device, text, sizeof(text)) == 0 ? text : "NVIDIA GPU";
        return true;
    }

    void Read(SysReadings& r) const {
        Utilization u{};
        if (utilization(device, &u) != 0) return;
        r.gpuValid = true;
        r.gpuLoad = u.gpu / 100.0;
        Memory m{};
        if (memory(device, &m) == 0) {
            r.vramUsedGB = static_cast<double>(m.used) / (1024.0 * 1024.0 * 1024.0);
            r.vramTotalGB = static_cast<double>(m.total) / (1024.0 * 1024.0 * 1024.0);
        }
    }

private:
    using Device = struct NvmlDevice*;
    struct Utilization { unsigned gpu, memory; };
    struct Memory { unsigned long long total, free, used; };

    void* lib = nullptr;
    Device device = nullptr;
    int (*shutdown)() = nullptr;
    int (*utilization)(Device, Utilization*) = nullptr;
    int (*memory)(Device, Memory*) = nullptr;
};

// Intel GPUs report no load, but count the milliseconds they spent idle in RC6; the load is
// the rest of the time between two samples.
struct IntelIdle {
    std::filesystem::path file;
    double lastIdleMs = -1.0;
    std::chrono::steady_clock::time_point lastTime;

    // Finds the idle counter of an i915 or xe card.
    static std::filesystem::path Find(const std::filesystem::path& card) {
        for (const char* rel : { "gt/gt0/rc6_residency_ms", "power/rc6_residency_ms", "device/tile0/gt0/gtidle/idle_residency_ms" }) {
            std::error_code ec;
            if (std::filesystem::exists(card / rel, ec)) return card / rel;
        }
        return {};
    }

    void Read(SysReadings& r) {
        double idleMs = 0.0;
        if (!ReadFileNumber(file, idleMs)) return;
        const auto now = std::chrono::steady_clock::now();
        double load = 0.0;
        if (lastIdleMs >= 0.0) {
            const double wallMs = std::chrono::duration<double, std::milli>(now - lastTime).count();
            if (wallMs > 0.0) load = std::clamp(1.0 - (idleMs - lastIdleMs) / wallMs, 0.0, 1.0);
        }
        lastIdleMs = idleMs;
        lastTime = now;
        r.gpuValid = true;
        r.gpuLoad = load;
    }
};

} // namespace

struct SysSampler::Impl {
    std::vector<CpuTicks> lastCores;
    unsigned long long lastTotal = 0;
    std::unordered_map<int, unsigned long long> lastProcTicks;
    std::string gpuName;
    std::filesystem::path amdDevice;
    Nvml nvml;
    bool haveNvml = false;
    IntelIdle intel;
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

    // Picks the first GPU with a load reading: amdgpu sysfs, then NVML, then an Intel idle counter.
    void FindGpu() {
        gpuSearched = true;
        std::vector<std::filesystem::path> cards;
        std::error_code ec;
        for (const auto& entry : std::filesystem::directory_iterator("/sys/class/drm", ec)) {
            const std::string name = entry.path().filename().string();
            // card0, card1...; connectors such as card0-HDMI-A-1 are not GPUs.
            if (name.rfind("card", 0) == 0 && name.find('-') == std::string::npos) cards.push_back(entry.path());
        }
        std::sort(cards.begin(), cards.end());
        for (const auto& card : cards) {
            if (std::filesystem::exists(card / "device" / "gpu_busy_percent", ec)) {
                amdDevice = card / "device";
                gpuName = "AMD GPU";
                return;
            }
        }
        if (nvml.Open(gpuName)) {
            haveNvml = true;
            return;
        }
        for (const auto& card : cards) {
            const std::string driver = std::filesystem::read_symlink(card / "device" / "driver", ec).filename().string();
            if (driver != "i915" && driver != "xe") continue;
            intel.file = IntelIdle::Find(card);
            if (!intel.file.empty()) {
                gpuName = "Intel GPU";
                return;
            }
        }
    }

    void ReadGpu(SysReadings& r) {
        if (!gpuSearched) FindGpu();
        if (haveNvml) {
            nvml.Read(r);
            return;
        }
        if (!intel.file.empty()) {
            intel.Read(r);
            return;
        }
        double busy = 0, used = 0, total = 0;
        if (amdDevice.empty() || !ReadFileNumber(amdDevice / "gpu_busy_percent", busy)) return;
        r.gpuValid = true;
        r.gpuLoad = busy / 100.0;
        if (ReadFileNumber(amdDevice / "mem_info_vram_used", used) &&
            ReadFileNumber(amdDevice / "mem_info_vram_total", total)) {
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

ProcessUsage ReadProcessUsage() {
    ProcessUsage u;
    rusage ru{};
    if (getrusage(RUSAGE_SELF, &ru) == 0) {
        u.cpuSeconds = ru.ru_utime.tv_sec + ru.ru_stime.tv_sec + (ru.ru_utime.tv_usec + ru.ru_stime.tv_usec) / 1e6;
    }
    long long pages = 0, resident = 0;
    std::ifstream statm("/proc/self/statm");
    if (statm >> pages >> resident) {
        u.ramMB = static_cast<double>(resident) * static_cast<double>(sysconf(_SC_PAGESIZE)) / (1024.0 * 1024.0);
    }
    return u;
}
