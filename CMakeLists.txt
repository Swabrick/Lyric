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

# ---- Dependencies ----

# Qt6: UI framework (Module 5)
find_package(Qt6 REQUIRED COMPONENTS Core Gui Quick)
qt_standard_project_setup()

# SQLite3: persistent shuffle-deck / playback-state storage (Module 2)
find_package(SQLite3 REQUIRED)

# GoogleTest: automated test suite (Section 5)
find_package(GTest REQUIRED)

# libmpv and FFTW3 ship pkg-config files rather than CMake package config
# files, so we go through PkgConfig for those two instead of find_package().
find_package(PkgConfig REQUIRED)
pkg_check_modules(MPV REQUIRED IMPORTED_TARGET mpv)      # Module 3: playback backend
pkg_check_modules(FFTW3 REQUIRED IMPORTED_TARGET fftw3)  # Module 1: FFT/DSP

enable_testing()

# ---- Subdirectories ----
add_subdirectory(src)

# tests/ arrives in a later batch of files - only add it once it exists,
# so this file keeps working as-is while we build the project incrementally.
if(EXISTS "${CMAKE_SOURCE_DIR}/tests/CMakeLists.txt")
    add_subdirectory(tests)
endif()
