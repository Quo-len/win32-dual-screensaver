// macOS backend of SysInfo.h: Mach host statistics for CPU and memory, libproc for processes.
// GPU load is not reported.
#include "SysInfo.h"
#include <algorithm>
#include <libproc.h>
#include <mach/mach.h>
#include <mach/mach_time.h>
#include <sys/resource.h>
#include <sys/sysctl.h>
#include <unordered_map>

namespace {

struct CpuTicks {
    unsigned long long busy = 0, total = 0;
};

std::vector<CpuTicks> ReadCpuTicks() {
    std::vector<CpuTicks> cores;
    natural_t count = 0;
    processor_info_array_t info = nullptr;
    mach_msg_type_number_t infoCount = 0;
    if (host_processor_info(mach_host_self(), PROCESSOR_CPU_LOAD_INFO, &count, &info, &infoCount) != KERN_SUCCESS)
        return cores;
    for (natural_t i = 0; i < count; ++i) {
        const integer_t* t = info + CPU_STATE_MAX * i;
        CpuTicks c;
        c.busy = static_cast<unsigned long long>(t[CPU_STATE_USER]) + t[CPU_STATE_SYSTEM] + t[CPU_STATE_NICE];
        c.total = c.busy + static_cast<unsigned long long>(t[CPU_STATE_IDLE]);
        cores.push_back(c);
    }
    vm_deallocate(mach_task_self(), reinterpret_cast<vm_address_t>(info), infoCount * sizeof(integer_t));
    return cores;
}

} // namespace

struct SysSampler::Impl {
    std::vector<CpuTicks> lastCores;
    std::unordered_map<int, uint64_t> lastProcNs;
    uint64_t lastSampleNs = 0;
    std::string gpuName;

    static uint64_t NowNs() {
        return clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
    }

    static double ToNs(uint64_t machTime) {
        static const mach_timebase_info_data_t tb = [] {
            mach_timebase_info_data_t t{};
            mach_timebase_info(&t);
            return t;
        }();
        return static_cast<double>(machTime) * tb.numer / tb.denom;
    }

    void ReadMemory(SysReadings& r) {
        uint64_t total = 0;
        size_t size = sizeof(total);
        sysctlbyname("hw.memsize", &total, &size, nullptr, 0);
        vm_statistics64_data_t vm{};
        mach_msg_type_number_t count = HOST_VM_INFO64_COUNT;
        uint64_t used = 0;
        if (host_statistics64(mach_host_self(), HOST_VM_INFO64, reinterpret_cast<host_info64_t>(&vm), &count) == KERN_SUCCESS) {
            used = (static_cast<uint64_t>(vm.active_count) + vm.wire_count + vm.compressor_page_count) * vm_kernel_page_size;
        }
        r.memTotalGB = static_cast<double>(total) / (1024.0 * 1024.0 * 1024.0);
        r.memUsedGB = static_cast<double>(used) / (1024.0 * 1024.0 * 1024.0);
    }

    void ReadProcesses(SysReadings& r, uint64_t elapsedNs, size_t coreCount) {
        std::vector<pid_t> pids(static_cast<size_t>(proc_listallpids(nullptr, 0)) + 64);
        const int n = proc_listallpids(pids.data(), static_cast<int>(pids.size() * sizeof(pid_t)));
        std::unordered_map<int, uint64_t> times;
        for (int i = 0; i < n; ++i) {
            proc_taskinfo info{};
            if (proc_pidinfo(pids[i], PROC_PIDTASKINFO, 0, &info, sizeof(info)) != sizeof(info)) continue;
            const uint64_t ns = static_cast<uint64_t>(ToNs(info.pti_total_user + info.pti_total_system));
            times[pids[i]] = ns;
            const auto prev = lastProcNs.find(pids[i]);
            char name[PROC_PIDPATHINFO_MAXSIZE] = {};
            proc_name(pids[i], name, sizeof(name));
            SysProcess row;
            row.name = name;
            row.pid = static_cast<unsigned long>(pids[i]);
            row.cpu = (prev != lastProcNs.end() && elapsedNs > 0 && coreCount > 0 && ns >= prev->second)
                ? 100.0 * static_cast<double>(ns - prev->second) / (static_cast<double>(elapsedNs) * coreCount)
                : 0.0;
            row.memMB = static_cast<double>(info.pti_resident_size) / (1024.0 * 1024.0);
            r.processes.push_back(row);
        }
        lastProcNs = std::move(times);
        std::sort(r.processes.begin(), r.processes.end(), [](const SysProcess& a, const SysProcess& b) {
            return a.cpu != b.cpu ? a.cpu > b.cpu : a.memMB > b.memMB;
        });
        if (r.processes.size() > 15) r.processes.resize(15);
    }

    SysReadings Sample(bool, bool withProcesses) {
        SysReadings r;
        const std::vector<CpuTicks> cores = ReadCpuTicks();
        double busySum = 0;
        for (size_t i = 0; i < cores.size(); ++i) {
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
        lastCores = cores;

        const uint64_t now = NowNs();
        const uint64_t elapsed = lastSampleNs ? now - lastSampleNs : 0;
        lastSampleNs = now;

        ReadMemory(r);
        if (withProcesses) ReadProcesses(r, elapsed, cores.size());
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
    mach_task_basic_info_data_t info{};
    mach_msg_type_number_t count = MACH_TASK_BASIC_INFO_COUNT;
    if (task_info(mach_task_self(), MACH_TASK_BASIC_INFO, reinterpret_cast<task_info_t>(&info), &count) == KERN_SUCCESS) {
        u.ramMB = static_cast<double>(info.resident_size) / (1024.0 * 1024.0);
    }
    return u;
}
