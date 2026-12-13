#include "Assets.h"
#include <climits>
#include "AssetsEmbedded.h"
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif

AssetView BadAppleAsset() {
    // cppcheck-suppress comparePointers ; begin and end mark the two ends of one embedded blob
    return { ds_bad_apple_begin, static_cast<size_t>(ds_bad_apple_end - ds_bad_apple_begin) };
}

AssetView RendererSourceAsset(int index) {
    if (index < 0 || index >= kRendererSourceCount) return {};
    const uint8_t* begin = kRendererSources[index].begin;
    return { begin, static_cast<size_t>(kRendererSources[index].end - begin) };
}

std::filesystem::path ExecutableDir() {
#ifdef __APPLE__
    char path[PATH_MAX];
    uint32_t size = sizeof(path);
    if (_NSGetExecutablePath(path, &size) != 0) return {};
    return std::filesystem::weakly_canonical(path).parent_path();
#else
    std::error_code ec;
    const std::filesystem::path exe = std::filesystem::read_symlink("/proc/self/exe", ec);
    return ec ? std::filesystem::path() : exe.parent_path();
#endif
}
