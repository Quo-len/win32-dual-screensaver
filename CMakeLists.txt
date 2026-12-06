cmake_minimum_required(VERSION 3.21)
project(DualSaver LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(SRC ${CMAKE_SOURCE_DIR}/dual-screensaver)

# Portable code: renderers' simulation helpers and the Rubik solver have no OS dependency.
add_library(dualsaver_portable STATIC
    ${SRC}/utils/RubikCube.cpp
    ${SRC}/utils/Clock.cpp
    ${SRC}/utils/SettingsStoreIni.cpp
)
target_include_directories(dualsaver_portable PUBLIC ${SRC}/utils)

# Everything renderers compile against must build without <windows.h>. This object library
# is never linked; it only proves that, on every OS (on Windows, windows.h is stubbed out).
file(GLOB CORE_RENDERERS CONFIGURE_DEPENDS ${SRC}/renderers/*.cpp)
file(GLOB CORE_SETTINGS  CONFIGURE_DEPENDS ${SRC}/settings/*.cpp)
add_library(dualsaver_core_check OBJECT
    ${CORE_RENDERERS} ${CORE_SETTINGS}
    ${SRC}/ScreensaverRegistry.cpp
    ${SRC}/utils/GlyphAtlas.cpp
    ${SRC}/utils/Perlin.cpp
    ${SRC}/utils/PixelCanvas.cpp
    ${SRC}/utils/RubikCube.cpp
    ${SRC}/utils/SettingsStoreIni.cpp
    ${SRC}/Settings.cpp
)
target_include_directories(dualsaver_core_check PRIVATE ${SRC} ${SRC}/utils ${SRC}/assets)
if(MSVC)
    target_compile_options(dualsaver_core_check PRIVATE /FI${CMAKE_SOURCE_DIR}/tests/no_windows.h /permissive-)
endif()

enable_testing()

add_executable(rubik_solver_test tests/rubik_solver_test.cpp)
target_link_libraries(rubik_solver_test PRIVATE dualsaver_portable)
add_test(NAME rubik_solver COMMAND rubik_solver_test)

add_executable(settings_store_test tests/settings_store_test.cpp)
target_link_libraries(settings_store_test PRIVATE dualsaver_portable)
add_test(NAME settings_store COMMAND settings_store_test)

if(NOT WIN32)
    # Linux and macOS backends of the platform services Windows gets from Win32 APIs.
    include(cmake/EmbedAssets.cmake)
    embed_assets(${CMAKE_BINARY_DIR}/generated ${SRC})
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${SRC}/renderers/RenderSource.cpp)
    set_source_files_properties(${EMBEDDED_ASSET_SOURCES} PROPERTIES OBJECT_DEPENDS "${EMBEDDED_ASSET_FILES}")
    if(APPLE)
        set(SYSINFO_SOURCE ${SRC}/utils/SysInfoMac.cpp)
    else()
        set(SYSINFO_SOURCE ${SRC}/utils/SysInfoLinux.cpp)
    endif()
    add_library(dualsaver_platform STATIC
        ${EMBEDDED_ASSET_SOURCES}
        ${SRC}/utils/AssetsPosix.cpp
        ${SRC}/utils/SettingsStorePosix.cpp
        ${SYSINFO_SOURCE}
    )
    target_include_directories(dualsaver_platform PUBLIC ${SRC}/utils ${CMAKE_BINARY_DIR}/generated)
    target_link_libraries(dualsaver_platform PUBLIC dualsaver_portable)

    add_executable(platform_services_test tests/platform_services_test.cpp)
    target_link_libraries(platform_services_test PRIVATE dualsaver_platform)
    add_test(NAME platform_services COMMAND platform_services_test
        ${SRC}/assets/bad_apple.bin ${SRC}/renderers/RenderASCIIQuarium.cpp)
endif()

if(WIN32)
    file(GLOB RENDERERS CONFIGURE_DEPENDS ${SRC}/renderers/*.cpp)
    file(GLOB SETTINGS  CONFIGURE_DEPENDS ${SRC}/settings/*.cpp)
    file(GLOB UTILS     CONFIGURE_DEPENDS ${SRC}/utils/*.cpp)
    list(SORT RENDERERS CASE INSENSITIVE)
    list(SORT SETTINGS CASE INSENSITIVE)
    list(FILTER UTILS EXCLUDE REGEX "(Posix|Linux|Mac)\\.cpp$")
    list(SORT UTILS CASE INSENSITIVE)

    # Same source order as the Visual Studio project: with /fp:fast and whole-program
    # optimization the link order can change floating-point results, which the golden
    # frame test would catch.
    add_executable(DualScreenSaver WIN32
        ${SRC}/dual-screensaver.cpp
        ${SRC}/Benchmark.cpp
        ${SRC}/ScreensaverRegistry.cpp
        ${RENDERERS} ${SETTINGS} ${UTILS}
        ${SRC}/Settings.cpp
        ${SRC}/ConfigUI.cpp
        ${SRC}/dual-screensaver.rc
    )
    target_include_directories(DualScreenSaver PRIVATE ${SRC} ${SRC}/utils ${SRC}/assets)
    target_compile_definitions(DualScreenSaver PRIVATE WIN32 _WINDOWS UNICODE _UNICODE $<$<CONFIG:Release>:NDEBUG>)
    target_link_options(DualScreenSaver PRIVATE /DELAYLOAD:gdiplus.dll /DELAYLOAD:dwmapi.dll)
    set_target_properties(DualScreenSaver PROPERTIES OUTPUT_NAME_DEBUG DualScreenSaver-Debug)

    add_custom_command(TARGET DualScreenSaver POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:DualScreenSaver>
                $<TARGET_FILE_DIR:DualScreenSaver>/$<TARGET_FILE_BASE_NAME:DualScreenSaver>.scr
        COMMENT "Creating .scr screensaver binary")

    add_test(NAME golden_frames
        COMMAND DualScreenSaver --golden ${CMAKE_SOURCE_DIR}/tests/golden/windows.txt
        WORKING_DIRECTORY ${CMAKE_BINARY_DIR})
endif()

if(MSVC)
    # Same code generation as the Visual Studio project: static runtime, /O2, fast floating
    # point, function-level linking, intrinsics, SDL checks, whole-program optimization.
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    foreach(t dualsaver_portable rubik_solver_test settings_store_test DualScreenSaver)
        if(TARGET ${t})
            set_property(TARGET ${t} PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
            target_compile_options(${t} PRIVATE /permissive- /sdl /Zc:inline /GS /FS
                $<$<CONFIG:Release>:/O2 /Oi /Gy /fp:fast /GL>)
        endif()
    endforeach()
    target_link_options(DualScreenSaver PRIVATE $<$<CONFIG:Release>:/LTCG:incremental /OPT:REF /OPT:ICF>)
else()
    foreach(t dualsaver_portable dualsaver_platform rubik_solver_test settings_store_test platform_services_test)
        target_compile_options(${t} PRIVATE -Wall -Wextra $<$<CONFIG:Release>:-O2 -ffast-math>)
    endforeach()
endif()
