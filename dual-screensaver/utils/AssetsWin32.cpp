#include "Assets.h"
#include <windows.h>
#include <string>
#include "../Resource.h"

static AssetView LoadRcData(int id) {
    HMODULE mod = GetModuleHandle(NULL);
    HRSRC res = FindResource(mod, MAKEINTRESOURCE(id), RT_RCDATA);
    if (!res) return {};
    HGLOBAL mem = LoadResource(mod, res);
    const void* bytes = mem ? LockResource(mem) : nullptr;
    const DWORD size = SizeofResource(mod, res);
    if (!bytes || size == 0) return {};
    return { static_cast<const uint8_t*>(bytes), static_cast<size_t>(size) };
}

AssetView BadAppleAsset() {
    return LoadRcData(IDR_BAD_APPLE_BIN);
}

AssetView RendererSourceAsset(int index) {
    return index >= 0 ? LoadRcData(IDR_SOURCE_0 + index) : AssetView{};
}

std::filesystem::path ExecutableDir() {
    std::wstring path(MAX_PATH, L'\0');
    for (;;) {
        const DWORD n = GetModuleFileNameW(NULL, path.data(), static_cast<DWORD>(path.size()));
        if (n == 0) return {};
        if (n < path.size()) {
            path.resize(n);
            break;
        }
        path.resize(path.size() * 2);
    }
    return std::filesystem::path(path).parent_path();
}
