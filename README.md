# Lyric Media Engine

A native, high-performance desktop media player built in C++20/23, developed as a
university capstone project (CS/SE 4900 - Advanced Systems Programming Capstone).

**Status:** Scaffolding stage — toolchain verified, dependencies wired, no engine
modules implemented yet.

## Tech stack

| Piece | Choice |
|---|---|
| Language | C++20/23 |
| UI | Qt6 (QML + C++) |
| Playback backend | libmpv |
| State database | SQLite3 |
| Testing | GoogleTest |
| FFT / DSP | FFTW3 |
| Build system | CMake + Ninja |
| Target platform | Windows 11 (Linux support planned later) |
| Toolchain | MSYS2 CLANG64 (clang/clang++) |

## Prerequisites

You need MSYS2 installed at `C:\msys64` with the CLANG64 environment, and the
following packages installed via the **MSYS2 CLANG64** shell:

```powershell
pacman -S --needed mingw-w64-clang-x86_64-toolchain mingw-w64-clang-x86_64-cmake mingw-w64-clang-x86_64-ninja mingw-w64-clang-x86_64-qt6-base mingw-w64-clang-x86_64-qt6-declarative mingw-w64-clang-x86_64-qt6-tools mingw-w64-clang-x86_64-mpv mingw-w64-clang-x86_64-sqlite3 mingw-w64-clang-x86_64-gtest mingw-w64-clang-x86_64-fftw
```

`C:\msys64\clang64\bin` must also be on your Windows `PATH` so the compiler and
runtime DLLs (Qt, mpv, sqlite3, fftw3) can be found.

## Building

```powershell
cmake --preset windows-clang64-debug
```

*How to verify:* Configure output ends with `-- Build files have been written to: ...`
and no `find_package`/`pkg_check_modules` line reports "not found".

```powershell
cmake --build --preset windows-clang64-debug
```

*How to verify:* Ends with `[N/N] Linking CXX executable bin\lyric.exe` and no errors.

## Running

```powershell
.\build\debug\bin\lyric.exe
```

*How to verify:* A small window titled "Lyric - Environment Check" appears with the
text "Lyric toolchain is working."

## Project structure

```
Lyric/
├── CMakeLists.txt          # Root build config
├── CMakePresets.json       # CLANG64-configured build presets
├── cmake/                  # Shared CMake helper modules
├── src/
│   ├── main.cpp
│   ├── core/                # Module 1+2: audio DSP, crossfade, shuffle engine
│   ├── video/                # Module 3: hardware video + subtitles
│   ├── catalog/               # Module 4: series sequence parser
│   ├── ui/                    # Module 5: QML files + C++ backend bridge
│   └── platform/              # Module 6: MPRIS/SMTC OS integration
├── include/Lyric/           # Public headers, mirrors src/ layout
├── tests/                   # GoogleTest suite, mirrors src/ layout
├── resources/                # Icons, default QML assets
└── docs/                      # ADR + Doxygen config
```

## License

TBD.
