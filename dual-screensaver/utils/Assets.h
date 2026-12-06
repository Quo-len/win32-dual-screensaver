#pragma once
#include <cstddef>
#include <cstdint>
#include <filesystem>

// Read-only data built into the executable. On Windows these are the RCDATA resources in
// dual-screensaver.rc; other platforms provide the same functions from generated arrays.
struct AssetView {
    const uint8_t* data = nullptr;
    size_t size = 0;
};

// assets/bad_apple.bin
AssetView BadAppleAsset();

// renderers/*.cpp, in the order RenderSource.cpp lists them.
AssetView RendererSourceAsset(int index);

// Folder holding the running executable.
std::filesystem::path ExecutableDir();
