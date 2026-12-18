cmake_minimum_required(VERSION 3.21)
project(DualSaver VERSION 1.3.0 LANGUAGES CXX)
if(APPLE)
    # Enabled here, before SDL's subproject enables OBJC, so the top level gets both rule sets.
    enable_language(OBJC OBJCXX)
endif()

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
target_include_directories(dualsaver_portable PUBLIC ${SRC}/utils ${SRC}/gfx)

# Everything renderers compile against must build without <windows.h>. This object library
# is never linked; it only proves that, on every OS (on Windows, windows.h is stubbed out).
file(GLOB CORE_RENDERERS CONFIGURE_DEPENDS ${SRC}/renderers/*.cpp)
file(GLOB CORE_SETTINGS  CONFIGURE_DEPENDS ${SRC}/settings/*.cpp)
add_library(dualsaver_core_check OBJECT
    ${CORE_RENDERERS} ${CORE_SETTINGS}
    ${SRC}/core/ScreensaverRegistry.cpp
    ${SRC}/gfx/GlyphAtlas.cpp
    ${SRC}/gfx/Overlay.cpp
    ${SRC}/utils/Perlin.cpp
    ${SRC}/gfx/PixelCanvas.cpp
    ${SRC}/gfx/RetroCanvas.cpp
    ${SRC}/utils/RubikCube.cpp
    ${SRC}/utils/SettingsStoreIni.cpp
    ${SRC}/core/Settings.cpp
)
target_include_directories(dualsaver_core_check PRIVATE ${SRC} ${SRC}/core ${SRC}/gfx ${SRC}/utils ${SRC}/assets)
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

add_executable(retro_canvas_test tests/retro_canvas_test.cpp ${SRC}/gfx/RetroCanvas.cpp)
target_link_libraries(retro_canvas_test PRIVATE dualsaver_portable)
add_test(NAME retro_canvas COMMAND retro_canvas_test)

add_executable(overlay_test tests/overlay_test.cpp ${SRC}/gfx/Overlay.cpp ${SRC}/gfx/PixelCanvas.cpp)
target_include_directories(overlay_test PRIVATE ${SRC} ${SRC}/core ${SRC}/gfx ${SRC}/utils)
add_test(NAME overlay COMMAND overlay_test)

# The settings window model with its own fake savers; settings go through the OS store.
add_executable(settings_model_test tests/settings_model_test.cpp
    ${SRC}/core/SettingsModel.cpp ${SRC}/core/ScreensaverRegistry.cpp ${SRC}/core/Settings.cpp
    ${SRC}/gfx/Overlay.cpp ${SRC}/gfx/PixelCanvas.cpp)
target_include_directories(settings_model_test PRIVATE ${SRC} ${SRC}/core ${SRC}/gfx)
if(WIN32)
    target_sources(settings_model_test PRIVATE ${SRC}/platform/win32/SettingsStoreWin32.cpp)
    target_link_libraries(settings_model_test PRIVATE dualsaver_portable advapi32)
endif()
add_test(NAME settings_model COMMAND settings_model_test)

if(NOT WIN32)
    # Linux and macOS backends of the platform services Windows gets from Win32 APIs.
    include(cmake/EmbedAssets.cmake)
    embed_assets(${CMAKE_BINARY_DIR}/generated ${SRC})
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${SRC}/renderers/RenderSource.cpp)
    set_source_files_properties(${EMBEDDED_ASSET_SOURCES} PROPERTIES OBJECT_DEPENDS "${EMBEDDED_ASSET_FILES}")
    if(APPLE)
        set(SYSINFO_SOURCE ${SRC}/platform/posix/SysInfoMac.cpp)
    else()
        set(SYSINFO_SOURCE ${SRC}/platform/posix/SysInfoLinux.cpp)
    endif()
    add_library(dualsaver_platform STATIC
        ${EMBEDDED_ASSET_SOURCES}
        ${SRC}/platform/posix/AssetsPosix.cpp
        ${SRC}/platform/posix/SettingsStorePosix.cpp
        ${SRC}/utils/SysInfo.cpp
        ${SRC}/platform/posix/SysInfoPosix.cpp
        ${SYSINFO_SOURCE}
    )
    target_include_directories(dualsaver_platform PUBLIC ${SRC}/utils ${CMAKE_BINARY_DIR}/generated)
    target_link_libraries(dualsaver_platform PUBLIC dualsaver_portable ${CMAKE_DL_LIBS})

    add_executable(platform_services_test tests/platform_services_test.cpp)
    target_link_libraries(platform_services_test PRIVATE dualsaver_platform)
    target_link_libraries(settings_model_test PRIVATE dualsaver_platform)
    add_test(NAME platform_services COMMAND platform_services_test
        ${SRC}/assets/bad_apple.bin ${SRC}/renderers/RenderASCIIQuarium.cpp)
endif()

if(WIN32)
    file(GLOB RENDERERS CONFIGURE_DEPENDS ${SRC}/renderers/*.cpp)
    file(GLOB SETTINGS  CONFIGURE_DEPENDS ${SRC}/settings/*.cpp)
    file(GLOB GFX       CONFIGURE_DEPENDS ${SRC}/gfx/*.cpp)
    file(GLOB UTILS     CONFIGURE_DEPENDS ${SRC}/utils/*.cpp)
    file(GLOB CONFIG_UI CONFIGURE_DEPENDS ${SRC}/platform/win32/config/*.cpp)
    file(GLOB WIN32_HOST CONFIGURE_DEPENDS ${SRC}/platform/win32/host/*.cpp)
    set(WIN32_BACKENDS
        ${SRC}/platform/win32/AssetsWin32.cpp
        ${SRC}/platform/win32/BackBuffer.cpp
        ${SRC}/platform/win32/FontGdi.cpp
        ${SRC}/platform/win32/SettingsStoreWin32.cpp
        ${SRC}/platform/win32/SysInfoWin32.cpp
        ${SRC}/platform/win32/SystemMetrics.cpp
    )
    list(SORT RENDERERS CASE INSENSITIVE)
    list(SORT SETTINGS CASE INSENSITIVE)
    list(SORT GFX CASE INSENSITIVE)
    list(SORT UTILS CASE INSENSITIVE)
    list(SORT CONFIG_UI CASE INSENSITIVE)
    list(SORT WIN32_HOST CASE INSENSITIVE)

    # Same source order as the Visual Studio project: with /fp:fast and whole-program
    # optimization the link order can change floating-point results, which the golden
    # frame test would catch.
    add_executable(DualScreenSaver WIN32
        ${SRC}/platform/win32/dual-screensaver.cpp
        ${SRC}/platform/win32/Benchmark.cpp
        ${SRC}/core/ScreensaverRegistry.cpp
        ${SRC}/core/SettingsModel.cpp
        ${RENDERERS} ${SETTINGS} ${GFX} ${UTILS} ${WIN32_BACKENDS}
        ${SRC}/core/Settings.cpp
        ${CONFIG_UI}
        ${WIN32_HOST}
        ${SRC}/dual-screensaver.rc
    )
    target_include_directories(DualScreenSaver PRIVATE ${SRC} ${SRC}/core ${SRC}/gfx ${SRC}/utils ${SRC}/assets ${SRC}/platform/win32)
    target_compile_definitions(DualScreenSaver PRIVATE WIN32 _WINDOWS UNICODE _UNICODE $<$<CONFIG:Release>:NDEBUG>)
    target_link_options(DualScreenSaver PRIVATE /DELAYLOAD:gdiplus.dll /DELAYLOAD:dwmapi.dll)
    # The resource compiler reports no dependencies: rebuild the resources when a file they embed
    # changes (the Source saver shows the renderer files, so its golden frames depend on them)
    set_source_files_properties(${SRC}/dual-screensaver.rc PROPERTIES
        OBJECT_DEPENDS "${RENDERERS};${SRC}/assets/bad_apple.bin")
    set_target_properties(DualScreenSaver PROPERTIES OUTPUT_NAME_DEBUG DualScreenSaver-Debug)

    add_custom_command(TARGET DualScreenSaver POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:DualScreenSaver>
                $<TARGET_FILE_DIR:DualScreenSaver>/$<TARGET_FILE_BASE_NAME:DualScreenSaver>.scr
        COMMENT "Creating .scr screensaver binary")

    add_test(NAME golden_frames
        COMMAND DualScreenSaver --golden ${CMAKE_SOURCE_DIR}/tests/golden/windows.txt
        WORKING_DIRECTORY ${CMAKE_BINARY_DIR})

    add_executable(single_instance_test tests/single_instance_test.cpp)
    target_link_options(single_instance_test PRIVATE /ENTRY:wmainCRTStartup)
    add_test(NAME single_instance
        COMMAND single_instance_test $<TARGET_FILE:DualScreenSaver>)
endif()

# The SDL3 app: `dualsaver` on Linux and macOS; on Windows `DualSaver-sdl`, built only on
# request to compare with the Win32 host. Uses an installed SDL3, otherwise builds the pinned release.
if(WIN32)
    option(DUALSAVER_SDL "Build the SDL3 app" OFF)
else()
    option(DUALSAVER_SDL "Build the SDL3 app" ON)
endif()
if(DUALSAVER_SDL)
    include(FetchContent)
    find_package(SDL3 CONFIG QUIET)
    if(NOT SDL3_FOUND)
        set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
        set(SDL_SHARED OFF CACHE BOOL "" FORCE)
        set(SDL_STATIC ON CACHE BOOL "" FORCE)
        set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
        foreach(unused AUDIO CAMERA JOYSTICK HAPTIC HIDAPI SENSOR POWER DIALOG)
            set(SDL_${unused} OFF CACHE BOOL "" FORCE)
        endforeach()
        FetchContent_Declare(SDL3
            GIT_REPOSITORY https://github.com/libsdl-org/SDL.git
            GIT_TAG release-3.4.22
            GIT_SHALLOW TRUE)
        FetchContent_MakeAvailable(SDL3)
    endif()

    set(SDL_HOST_SOURCES
        ${SRC}/platform/sdl/HostSdl.cpp
        ${SRC}/platform/sdl/Harness.cpp
        ${SRC}/platform/sdl/ConfigScreen.cpp
        ${SRC}/platform/sdl/ConfigScreenModel.cpp
        ${SRC}/platform/sdl/ConfigScreenPaint.cpp
        ${SRC}/platform/sdl/ConfigScreenPreview.cpp
        ${SRC}/platform/sdl/ConfigScreenWidgets.cpp
        ${SRC}/platform/sdl/UiDraw.cpp)
    if(WIN32)
        # Same renderers and Win32 services (GDI fonts, registry, RCDATA) as DualScreenSaver,
        # so its golden frames must match tests/golden/windows.txt.
        add_executable(dualsaver ${SDL_HOST_SOURCES}
            ${SRC}/core/ScreensaverRegistry.cpp
            ${SRC}/core/SettingsModel.cpp
            ${RENDERERS} ${SETTINGS} ${GFX} ${UTILS} ${WIN32_BACKENDS}
            ${SRC}/core/Settings.cpp
            ${SRC}/dual-screensaver.rc)
        target_include_directories(dualsaver PRIVATE ${SRC}/platform/win32)
        set_target_properties(dualsaver PROPERTIES OUTPUT_NAME DualSaver-sdl)
        target_compile_definitions(dualsaver PRIVATE WIN32 _WINDOWS UNICODE _UNICODE $<$<CONFIG:Release>:NDEBUG>)
        target_link_libraries(dualsaver PRIVATE SDL3::SDL3)
        set(GOLDEN_FILE ${CMAKE_SOURCE_DIR}/tests/golden/windows.txt)
    else()
        FetchContent_Declare(stb
            GIT_REPOSITORY https://github.com/nothings/stb.git
            GIT_TAG 21866938dc8288aec83f31bb02e655a0d3847cd7)
        FetchContent_MakeAvailable(stb)
        # Every renderer plus the portable drawing code; hosts add their platform layer.
        set(PORTABLE_CORE_SOURCES
            ${CORE_RENDERERS} ${CORE_SETTINGS}
            ${SRC}/core/ScreensaverRegistry.cpp
            ${SRC}/core/SettingsModel.cpp
            ${SRC}/core/Settings.cpp
            ${SRC}/platform/posix/FontPosix.cpp
            ${SRC}/gfx/GlyphAtlas.cpp
            ${SRC}/gfx/Overlay.cpp
            ${SRC}/utils/Perlin.cpp
            ${SRC}/gfx/PixelCanvas.cpp
            ${SRC}/gfx/RetroCanvas.cpp)
        add_executable(dualsaver ${SDL_HOST_SOURCES} ${PORTABLE_CORE_SOURCES})
        target_include_directories(dualsaver PRIVATE ${stb_SOURCE_DIR})
        target_link_libraries(dualsaver PRIVATE dualsaver_platform SDL3::SDL3)
        target_compile_options(dualsaver PRIVATE -Wall -Wextra $<$<CONFIG:Release>:-O2 -ffast-math>)
        # Linux frames are compared with their own hashes (bundled font, gcc's libm);
        # macOS only runs the smoke test.
        if(NOT APPLE)
            set(GOLDEN_FILE ${CMAKE_SOURCE_DIR}/tests/golden/linux.txt)
        endif()
    endif()
    target_include_directories(dualsaver PRIVATE ${SRC} ${SRC}/core ${SRC}/gfx ${SRC}/utils ${SRC}/assets ${SRC}/platform/sdl)

    # macOS: DualSaver.app (the SDL app) and DualSaver.saver (a ScreenSaverView bundle for
    # System Settings). Both are ad-hoc signed by CI; release builds need a Developer ID.
    if(APPLE)
        set(MAC_ICON ${CMAKE_SOURCE_DIR}/packaging/macos/DualSaver.icns)
        set_source_files_properties(${MAC_ICON} PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
        target_sources(dualsaver PRIVATE ${MAC_ICON})
        set_target_properties(dualsaver PROPERTIES
            MACOSX_BUNDLE TRUE
            OUTPUT_NAME DualSaver
            MACOSX_BUNDLE_BUNDLE_NAME DualSaver
            MACOSX_BUNDLE_GUI_IDENTIFIER io.github.dualsaver.app
            MACOSX_BUNDLE_ICON_FILE DualSaver.icns
            MACOSX_BUNDLE_SHORT_VERSION_STRING ${PROJECT_VERSION}
            MACOSX_BUNDLE_BUNDLE_VERSION ${PROJECT_VERSION})

        add_library(DualSaverSaver MODULE ${SRC}/platform/macos/DualSaverView.mm ${PORTABLE_CORE_SOURCES} ${MAC_ICON})
        set_target_properties(DualSaverSaver PROPERTIES
            BUNDLE TRUE
            BUNDLE_EXTENSION saver
            OUTPUT_NAME DualSaver
            MACOSX_BUNDLE_INFO_PLIST ${CMAKE_SOURCE_DIR}/packaging/macos/Saver-Info.plist.in
            MACOSX_BUNDLE_BUNDLE_NAME DualSaver
            MACOSX_BUNDLE_GUI_IDENTIFIER io.github.dualsaver.saver
            MACOSX_BUNDLE_ICON_FILE DualSaver.icns
            MACOSX_BUNDLE_SHORT_VERSION_STRING ${PROJECT_VERSION}
            MACOSX_BUNDLE_BUNDLE_VERSION ${PROJECT_VERSION})
        target_include_directories(DualSaverSaver PRIVATE ${SRC} ${SRC}/core ${SRC}/gfx ${SRC}/utils ${SRC}/assets ${stb_SOURCE_DIR})
        target_link_libraries(DualSaverSaver PRIVATE dualsaver_platform "-framework ScreenSaver" "-framework Cocoa")
        target_compile_options(DualSaverSaver PRIVATE -Wall -Wextra $<$<CONFIG:Release>:-O2 -ffast-math>
            $<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>)
    endif()

    # Linux install layout and packages (cpack: .deb, .rpm, .tar.gz). The XScreenSaver module is
    # the same binary, linked into libexec/xscreensaver, with a config file generated from the
    # registry so every saver appears in xscreensaver-settings.
    if(UNIX AND NOT APPLE)
        include(GNUInstallDirs)
        add_custom_command(OUTPUT ${CMAKE_BINARY_DIR}/dualsaver.xml
            COMMAND dualsaver --xscreensaver-config ${CMAKE_BINARY_DIR}/dualsaver.xml
            DEPENDS dualsaver
            COMMENT "Writing the XScreenSaver module description")
        add_custom_target(dualsaver_xscreensaver_config ALL DEPENDS ${CMAKE_BINARY_DIR}/dualsaver.xml)
        install(TARGETS dualsaver RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
        install(FILES ${CMAKE_BINARY_DIR}/dualsaver.xml DESTINATION ${CMAKE_INSTALL_DATADIR}/xscreensaver/config)
        install(CODE "
            set(dir \"\$ENV{DESTDIR}\${CMAKE_INSTALL_PREFIX}/${CMAKE_INSTALL_LIBEXECDIR}/xscreensaver\")
            file(MAKE_DIRECTORY \"\${dir}\")
            file(CREATE_LINK ../../${CMAKE_INSTALL_BINDIR}/dualsaver \"\${dir}/dualsaver\" SYMBOLIC)")
        install(FILES packaging/linux/dualsaver.desktop packaging/linux/dualsaver-settings.desktop
            DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
        install(FILES packaging/dualsaver.png DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/256x256/apps)
        install(FILES README.md ${SRC}/assets/fonts/LICENSE-DejaVu.txt ${SRC}/assets/fonts/LICENSE-MPLUS.txt DESTINATION ${CMAKE_INSTALL_DOCDIR})

        set(CPACK_PACKAGE_NAME dualsaver)
        set(CPACK_PACKAGE_VENDOR DualSaver)
        set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "44 screensavers in one, fullscreen on every monitor")
        set(CPACK_PACKAGE_CONTACT "DualSaver maintainers")
        set(CPACK_PACKAGING_INSTALL_PREFIX /usr)
        set(CPACK_GENERATOR "DEB;RPM;TGZ" CACHE STRING "")
        set(CPACK_DEBIAN_FILE_NAME DEB-DEFAULT)
        set(CPACK_DEBIAN_PACKAGE_DEPENDS "libc6, libstdc++6")
        set(CPACK_DEBIAN_PACKAGE_RECOMMENDS "xscreensaver")
        set(CPACK_DEBIAN_PACKAGE_SECTION x11)
        set(CPACK_RPM_FILE_NAME RPM-DEFAULT)
        set(CPACK_RPM_PACKAGE_GROUP "Amusements/Graphics")
        set(CPACK_RPM_EXCLUDE_FROM_AUTO_FILELIST_ADDITION /usr/libexec /usr/share/applications
            /usr/share/icons /usr/share/icons/hicolor /usr/share/icons/hicolor/256x256
            /usr/share/icons/hicolor/256x256/apps /usr/share/xscreensaver /usr/share/xscreensaver/config)
        include(CPack)
    endif()

    # Every mode renders a few frames in a hidden window, without a display.
    add_test(NAME sdl_smoke COMMAND dualsaver --smoke)
    set_tests_properties(sdl_smoke PROPERTIES ENVIRONMENT "SDL_VIDEO_DRIVER=dummy;SDL_RENDER_DRIVER=software")
    if(GOLDEN_FILE)
        add_test(NAME sdl_golden COMMAND dualsaver --golden ${GOLDEN_FILE} WORKING_DIRECTORY ${CMAKE_BINARY_DIR})
    endif()
endif()

if(MSVC)
    # Same code generation as the Visual Studio project: static runtime, /O2, fast floating
    # point, function-level linking, intrinsics, SDL checks, whole-program optimization.
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    foreach(t dualsaver_portable rubik_solver_test settings_store_test retro_canvas_test settings_model_test
            DualScreenSaver dualsaver)
        if(TARGET ${t})
            set_property(TARGET ${t} PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
            target_compile_options(${t} PRIVATE /permissive- /sdl /Zc:inline /GS /FS
                $<$<CONFIG:Release>:/O2 /Oi /Gy /fp:fast /GL>)
        endif()
    endforeach()
    foreach(t DualScreenSaver dualsaver)
        if(TARGET ${t})
            target_link_options(${t} PRIVATE $<$<CONFIG:Release>:/LTCG:incremental /OPT:REF /OPT:ICF>)
        endif()
    endforeach()
else()
    foreach(t dualsaver_portable dualsaver_platform rubik_solver_test settings_store_test retro_canvas_test
            settings_model_test platform_services_test)
        target_compile_options(${t} PRIVATE -Wall -Wextra $<$<CONFIG:Release>:-O2 -ffast-math>)
    endforeach()
endif()
