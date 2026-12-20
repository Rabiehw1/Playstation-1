cmake_minimum_required(VERSION 3.20)
project(Scarab VERSION 0.1.0 LANGUAGES C CXX)

# Scarab: a PlayStation emulator for Arcadia.
# Beetle PSX HW (libretro core, built separately with its own Makefile as
# scarab-core.dll) + Scarab's own front end: window, OpenGL, sound, controllers and
# the Arcadia game menu.
#
# Releases are Windows only. SCARAB_DEV_LINUX builds the front end on Linux for
# development and automated tests.

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)

option(SCARAB_DEV_LINUX "Allow a Linux development build (not released)" OFF)
if(NOT WIN32 AND NOT SCARAB_DEV_LINUX)
    message(FATAL_ERROR "Scarab builds for 64-bit Windows (configure with -DSCARAB_DEV_LINUX=ON for a Linux development build)")
endif()
if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "Scarab builds for 64-bit systems only")
endif()

set(SCARAB_VERSION "${PROJECT_VERSION}" CACHE STRING "Version shown in the app and logs")
set(SCARAB_COMMIT "unknown" CACHE STRING "Source commit shown in logs")
configure_file(src/version.h.in ${CMAKE_BINARY_DIR}/generated/version.h @ONLY)

find_package(SDL2 REQUIRED)

# Debug symbols (PDB files), published beside each release so a crash or hang dump
# from a user's machine can be read.
if(MSVC)
    add_compile_options("$<$<COMPILE_LANGUAGE:C,CXX>:/Zi;/FS;/utf-8>")
    add_link_options(/DEBUG /OPT:REF /OPT:ICF)
endif()

add_library(scarab-imgui STATIC
    external/imgui/imgui.cpp
    external/imgui/imgui_draw.cpp
    external/imgui/imgui_tables.cpp
    external/imgui/imgui_widgets.cpp)
target_include_directories(scarab-imgui PUBLIC external/imgui)
target_compile_definitions(scarab-imgui PUBLIC IMGUI_DISABLE_OBSOLETE_FUNCTIONS IMGUI_DISABLE_DEMO_WINDOWS)

if(WIN32)
    enable_language(RC)
    add_executable(scarab WIN32 src/power-on.cpp src/scarab.rc)
    target_link_libraries(scarab PRIVATE mfuuid uuid windowscodecs d3d11 dxgi)
else()
    add_executable(scarab)
endif()
target_sources(scarab PRIVATE
    src/main.cpp
    src/audio.cpp
    src/core.cpp
    src/gl.cpp
    src/input.cpp
    src/log.cpp
    src/menu.cpp
    src/session.cpp
    src/settings.cpp
    src/video.cpp)
target_include_directories(scarab PRIVATE
    src
    ${CMAKE_BINARY_DIR}/generated
    external/stb
    external/beetle-psx/libretro-common/include)
target_link_libraries(scarab PRIVATE scarab-imgui)

if(WIN32)
    target_compile_definitions(scarab PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS _WIN32_WINNT=0x0A00 UNICODE _UNICODE)
    target_link_libraries(scarab PRIVATE SDL2::SDL2 SDL2::SDL2main shell32 ole32 dbghelp)

    # Manual test on a GPU with WGL_NV_DX_interop2. No game or capture permission needed.
    add_executable(scarab-tv-test EXCLUDE_FROM_ALL tests/tv_presenter.cpp src/gl.cpp)
    target_include_directories(scarab-tv-test PRIVATE src)
    target_compile_definitions(scarab-tv-test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN _WIN32_WINNT=0x0A00)
    target_link_libraries(scarab-tv-test PRIVATE SDL2::SDL2 d3d11 dxgi)
else()
    if(TARGET SDL2::SDL2)
        target_link_libraries(scarab PRIVATE SDL2::SDL2)
    else()
        target_include_directories(scarab PRIVATE ${SDL2_INCLUDE_DIRS})
        target_link_libraries(scarab PRIVATE ${SDL2_LIBRARIES})
    endif()
    target_link_libraries(scarab PRIVATE ${CMAKE_DL_LIBS} pthread)
endif()

add_custom_command(TARGET scarab POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory $<TARGET_FILE_DIR:scarab>/data
    COMMAND ${CMAKE_COMMAND} -E touch $<TARGET_FILE_DIR:scarab>/data/arcadia-startup-v1
    COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_SOURCE_DIR}/data/fonts $<TARGET_FILE_DIR:scarab>/data/fonts)
