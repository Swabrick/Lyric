# Lyric Media Engine

A native desktop media player written in C++20/23: a gapless audio engine with
loudness-matched crossfades, a 10-band equaliser and headphone crossfeed; a
shuffle that never repeats a song until all have played - even across restarts;
GPU-decoded video with subtitles and resume; a series cataloguer that finds
missing episodes and quality mismatches; and a custom Qt Quick interface with an
audio-reactive idle screen. Developed as a university capstone project
(CS/SE 4900 - Advanced Systems Programming Capstone).

**Status:** all six modules implemented. Windows 11 is the target; Linux builds
(including MPRIS). Known gaps are listed under [Limitations](#limitations).

## Tech stack

| Piece | Choice |
|---|---|
| Language | C++20/23 |
| UI | Qt 6 (QML + C++), see ADR 0003 |
| Audio | miniaudio output, FFmpeg decode, FFTW3, own DSP |
| Video | libmpv (hardware decode), see ADR 0006 |
| State | SQLite3 (library, shuffle decks, video resume) |
| Testing | GoogleTest |
| Build | CMake 3.22+ and Ninja |
| Toolchain | MSYS2 CLANG64 (clang/clang++) on Windows 11 |

## Prerequisites

MSYS2 at `C:\msys64` with the CLANG64 environment, and these packages, installed
from the **MSYS2 CLANG64** shell:

```powershell
pacman -S --needed mingw-w64-clang-x86_64-toolchain mingw-w64-clang-x86_64-cmake mingw-w64-clang-x86_64-ninja mingw-w64-clang-x86_64-qt6-base mingw-w64-clang-x86_64-qt6-declarative mingw-w64-clang-x86_64-qt6-tools mingw-w64-clang-x86_64-mpv mingw-w64-clang-x86_64-sqlite3 mingw-w64-clang-x86_64-gtest mingw-w64-clang-x86_64-fftw mingw-w64-clang-x86_64-doxygen
```

(`doxygen` is optional, only for the `docs` target.) `C:\msys64\clang64\bin`
must be on your Windows `PATH` so the runtime DLLs (Qt, mpv, sqlite3, fftw3) are found.

## Building

```powershell
cmake --preset windows-clang64-debug
```

*How to verify:* ends with `-- Build files have been written to: ...`; no
`find_package`/`pkg_check_modules` line says "not found".

```powershell
cmake --build --preset windows-clang64-debug
```

*How to verify:* ends with `Linking CXX executable bin\lyric.exe`, with no errors and
no warnings (the build uses `-Wall -Wextra -Wpedantic`).

## Running

```powershell
.\build\debug\bin\lyric.exe
```

Optionally pass files: `lyric.exe song.mp3` or `lyric.exe movie.mkv`.
*How to verify:* the Lyric window opens on Home; Settings -> Add music folder.
See the [user manual](docs/USER_MANUAL.md).

## Testing

```powershell
ctest --test-dir build/debug --output-on-failure
```

*How to verify:* every test passes. How the suite is organised, how to measure
coverage and the figures reached are in [docs/TESTING.md](docs/TESTING.md).

## Documentation

| | |
|---|---|
| [User manual](docs/USER_MANUAL.md) | using Lyric |
| [Architecture overview](docs/ARCHITECTURE.md) | how the pieces fit, where each handout item lives |
| [ADRs](docs/adr) | 0001 audio/video split - 0002 streams & plugin ABI - 0003 UI - 0004 audio threading - 0005 shuffle decks - 0006 video/GPU - 0007 OS media - 0008 online content |
| API reference | `cmake --build build/debug --target docs`, then open `build/debug/docs/html/index.html` |

## Project structure

```
Lyric/
|-- CMakeLists.txt, CMakePresets.json, cmake/
|-- assets/                  # application icon (.ico, .png) and the Windows resource file
|-- include/Lyric/           # public headers: core/ visual/ series/ video/ plugin/
|-- src/
|   |-- core/                # audio engine, shuffle, library, settings, plugins, streams
|   |-- visual/              # K-Means palette, FFT spectrum
|   |-- series/              # filename parsing, catalogue, probing, quality analysis
|   |-- video/               # libmpv wrapper, resume store, video session
|   `-- ui/                  # QML screens and the Qt controllers that adapt the libraries
|-- tests/                   # GoogleTest suites mirroring the libraries
|-- tools/sandbox/           # headless build/test harnesses used during development
`-- docs/                    # manual, architecture, ADRs, Doxygen config
```

## Limitations

- **Windows SMTC** (lock-screen card, volume-flyout tile): not implemented - the media
  keys, Bluetooth headset buttons, a tray icon and track-change pop-ups work instead
  (ADR 0007). Linux has full MPRIS.
- **Changes to EQ, crossfeed and plugins are heard after up to ~5 s**: the engine runs
  that far ahead of the speakers (ADR 0004).
- The artwork blur on Now Playing needs Qt 6.5 or newer; older Qt shows the plain colour glow.
- Mica / Acrylic need Windows 11 (22H2 for Acrylic); elsewhere the window stays solid.

## License

TBD.
