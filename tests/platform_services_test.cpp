// Checks the Linux and macOS backends of Assets.h, SysInfo.h and OpenSettingsStore.
#include "Assets.h"
#include "SettingsStore.h"
#include "SysInfo.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <thread>

static int failures = 0;

static void Check(bool ok, const char* what) {
    if (!ok) {
        std::printf("FAIL: %s\n", what);
        ++failures;
    }
}

int main(int argc, char** argv) {
    // argv[1]: bad_apple.bin, argv[2]: the first renderer source, to compare sizes with.
    Check(argc == 3, "usage: platform_services_test <bad_apple.bin> <first renderer source>");
    if (argc == 3) {
        Check(BadAppleAsset().size == std::filesystem::file_size(argv[1]), "bad apple asset size");
        const AssetView source = RendererSourceAsset(0);
        Check(source.size == std::filesystem::file_size(argv[2]), "first renderer source size");
        Check(source.data && std::memcmp(source.data, "#include", 8) == 0, "renderer source text");
    }
    Check(RendererSourceAsset(-1).data == nullptr && RendererSourceAsset(1000).data == nullptr, "out of range source");
    Check(!ExecutableDir().empty() && std::filesystem::is_directory(ExecutableDir()), "executable dir");

    SysSampler sampler;
    sampler.Sample(true, true);
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    const SysReadings r = sampler.Sample(true, true);
    Check(!r.cores.empty(), "cpu cores");
    Check(r.total >= 0.0 && r.total <= 1.0, "cpu total in range");
    Check(r.memTotalGB > 0.0 && r.memUsedGB > 0.0 && r.memUsedGB <= r.memTotalGB, "memory figures");
    Check(!r.processes.empty() && r.processes.size() <= 15, "process list");

    const std::filesystem::path home = std::filesystem::temp_directory_path() / "dualsaver_platform_test";
    std::filesystem::remove_all(home);
    std::filesystem::create_directories(home);
    setenv("HOME", home.c_str(), 1);
    setenv("XDG_CONFIG_HOME", "", 1);
    Check(OpenSettingsStore(false) == nullptr, "no settings before the first write");
    OpenSettingsStore(true)->Write32(L"ModePrimary", 41);
    uint32_t mode = 0;
    auto store = OpenSettingsStore(false);
    Check(store && store->Read32(L"ModePrimary", mode) && mode == 41, "settings round trip");
    std::filesystem::remove_all(home);

    if (failures == 0) std::printf("platform services: all checks passed\n");
    return failures == 0 ? 0 : 1;
}
