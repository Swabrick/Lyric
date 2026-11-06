cmake_minimum_required(VERSION 3.22)

project(Lyric
    VERSION 0.1.0
    DESCRIPTION "Lyric Media Engine - a native C++ desktop media player"
    LANGUAGES CXX
)

# ---- Global C++ standard ----
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Export compile_commands.json so VS Code's C/C++ extension (and clangd, if you
# ever switch to it) gets accurate IntelliSense.
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Put every built executable/DLL in one place regardless of which subfolder
# defines it, so `./build/<config>/bin/lyric.exe` is always the answer.
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

# ---- Our own CMake helper modules (cmake/) ----
list(APPEND CMAKE_MODULE_PATH "${CMAKE_SOURCE_DIR}/cmake")
include(CopyRuntimeDependencies)  # provides copy_runtime_dependencies_for_targets(...)
include(CompilerWarnings)          # provides lyric_enable_warnings(<target>)

# ---- Dependencies ----

# Qt6: UI framework (Module 5)
find_package(Qt6 6.4 REQUIRED COMPONENTS Core Gui Qml Quick OPTIONAL_COMPONENTS DBus)
qt_standard_project_setup()

# SQLite3: persistent shuffle-deck / playback-state storage (Module 2)
find_package(SQLite3 REQUIRED)

# GoogleTest: automated test suite (Section 5)
find_package(GTest REQUIRED)
include(GoogleTest)  # provides gtest_discover_tests(), used in tests/CMakeLists.txt

# Libraries that ship pkg-config files rather than CMake package config
# files go through PkgConfig instead of find_package().
find_package(PkgConfig REQUIRED)

# libmpv: video playback backend (Module 3 - see docs/adr/0001).
#
# NOT using pkg_check_modules here: MSYS2's mpv.pc ships with a known
# packaging quirk where its paths don't auto-correct to the real install
# location the way our other .pc-based dependencies did (CMake reports
# "includes non-existent path ... /clang64/include" - a documented MSYS2
# issue, not something wrong on our end). Locating the header and import
# library directly sidesteps the broken .pc file entirely.
# MSYS2 may be installed elsewhere than C:/msys64: set LYRIC_MSYS2_ROOT (or run from the CLANG64 shell, which sets
# MSYSTEM_PREFIX). On Linux/macOS the normal system paths are searched as well.
set(LYRIC_MSYS2_ROOT "C:/msys64" CACHE PATH "Where MSYS2 is installed (Windows builds)")
find_path(MPV_INCLUDE_DIR mpv/client.h PATHS "${LYRIC_MSYS2_ROOT}/clang64/include" "$ENV{MSYSTEM_PREFIX}/include")
find_library(MPV_LIBRARY NAMES mpv PATHS "${LYRIC_MSYS2_ROOT}/clang64/lib" "$ENV{MSYSTEM_PREFIX}/lib")

if(NOT MPV_INCLUDE_DIR OR NOT MPV_LIBRARY)
    message(FATAL_ERROR "Could not find libmpv - checked ${LYRIC_MSYS2_ROOT}/clang64 and the system paths. "
                        "Install it (pacman -S mingw-w64-clang-x86_64-mpv) or set -DLYRIC_MSYS2_ROOT=<where MSYS2 is>.")
endif()

# Named to match what pkg_check_modules(... IMPORTED_TARGET) would have
# produced, so every other CMakeLists.txt that links against
# PkgConfig::MPV needs zero changes.
add_library(PkgConfig::MPV INTERFACE IMPORTED)
set_target_properties(PkgConfig::MPV PROPERTIES
    INTERFACE_INCLUDE_DIRECTORIES "${MPV_INCLUDE_DIR}"
    INTERFACE_LINK_LIBRARIES "${MPV_LIBRARY}"
)

# FFTW3: FFT/DSP (Module 1's spectrum analysis / visualizer)
pkg_check_modules(FFTW3 REQUIRED IMPORTED_TARGET fftw3)

# FFmpeg: used ONLY for our custom audio decode pipeline (Module 1).
# Video decode/playback goes through libmpv instead - see docs/adr/0001.
pkg_check_modules(AVCODEC    REQUIRED IMPORTED_TARGET libavcodec)
pkg_check_modules(AVFORMAT   REQUIRED IMPORTED_TARGET libavformat)
pkg_check_modules(AVUTIL     REQUIRED IMPORTED_TARGET libavutil)
pkg_check_modules(SWRESAMPLE REQUIRED IMPORTED_TARGET libswresample)

enable_testing()

# ---- Subdirectories ----
add_subdirectory(src)

if(EXISTS "${CMAKE_SOURCE_DIR}/tests/CMakeLists.txt")
    add_subdirectory(tests)
endif()

# ---- Runtime DLL deployment ----
# One combined step, run once after EVERY executable above exists, so
# there's no risk of several per-target copy steps racing each other
# during a parallel build (see cmake/CopyRuntimeDependencies.cmake).
copy_runtime_dependencies_for_targets(lyric lyric_tests lyric_audio_smoketest lyric_video_smoketest lyric_series_smoketest)

# ---- API documentation (Doxygen) -------------------------------------------------
# `cmake --build <dir> --target docs` writes HTML to <dir>/docs/html (open index.html).
# Doxygen is optional: without it the target simply is not created.
find_package(Doxygen QUIET)
if(DOXYGEN_FOUND)
    configure_file(${CMAKE_SOURCE_DIR}/docs/Doxyfile.in ${CMAKE_BINARY_DIR}/Doxyfile @ONLY)
    add_custom_target(docs
        COMMAND ${DOXYGEN_EXECUTABLE} ${CMAKE_BINARY_DIR}/Doxyfile
        WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
        COMMENT "Generating API documentation with Doxygen"
        VERBATIM)
else()
    message(STATUS "Doxygen not found: the 'docs' target is not available")
endif()
