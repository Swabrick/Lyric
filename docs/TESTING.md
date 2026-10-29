# Testing

Lyric has three layers of tests. Everything that decides something is covered by plain GoogleTest
unit tests; the Qt layer is exercised by a headless harness; a few things can only be checked by hand.

## 1. Unit tests (GoogleTest) - `tests/`

```powershell
ctest --test-dir build/debug --output-on-failure
```

*How to verify:* every test passes (477 at the time of writing).

| Area | Suites (examples) |
|---|---|
| Audio engine | `popFrame` (a frame is taken whole or not at all), transport, crossfade, gapless, queue editing, DSP controls (EQ, BS2B, plugin filter), ring buffer, loudness, tempo/key, transition planner |
| Shuffle (Module 2) | `ShuffleEngine`, `ContextDeck` (non-repeat across restarts, crash rollback, mid-deck insertion, cycles, 20k tracks), `QueueFeeder` |
| Library / settings | database, scanner, metadata, lyrics, `SettingsStore`, `IdleTimer` |
| Online | online play list rules in `QueueFeeder` (never the local library, extendable, no shuffle history), `HttpInputStream` (range pieces, a small first piece, seeking, headers, decoding from an address, `fetchAll`; against an in-process range server), `FeedMix` (the 60/40 weave) |
| Home / Discover data | `LocalBrowse`: which folder a song is under, grouping songs by folder, the daily suggestions (unplayed songs, favourite artists, two per artist, stable per day) |
| Video (Module 3) | `VideoSession` with a fake backend and clock, `OverlayVisibility`, `PlaybackStateStore` (incl. upgrading an old database) |
| Series (Module 4) | filename parser, catalogue gaps, quality analyser, `SeriesLibrary` (scan, gaps, anomalies, next episode) |
| Visual (Module 5) | K-Means convergence, spectrum analyser, bar resampling/smoothing |
| Plugins / streams | plugin loader (good, bad version, not a library), `PluginManager`, `InputStreamRegistry` |

Audio tests run the real engine into a **recording sink** (`tests/support/RecordingSink.hpp`) instead of a sound card, so they are fast and deterministic.

## 2. Warnings policy

The build enables `-Wall -Wextra -Wpedantic` (`/W4` on MSVC) on every first-party target (`cmake/CompilerWarnings.cmake`); third-party miniaudio is exempt. Pass `-DLYRIC_WARNINGS_AS_ERRORS=ON` to make any warning fail the build.

**Result:** compiled with clang 18 and those flags, the engine libraries and all tests produce **zero warnings**; all 19 Qt/UI sources and the mpv wrapper also check clean, and the Windows media-keys / tray / pop-up file is warning-free under mingw-w64 g++.

## 3. Sanitizers

The whole unit-test suite passes under AddressSanitizer + UndefinedBehaviorSanitizer (the latest run had leak detection ON: no errors, no leaks). To repeat it:

```powershell
cmake -S . -B build/asan -G Ninja -DCMAKE_BUILD_TYPE=Debug -DCMAKE_CXX_FLAGS="-fsanitize=address,undefined -fno-omit-frame-pointer"
cmake --build build/asan
ctest --test-dir build/asan --output-on-failure
```

*How to verify:* no `ERROR: AddressSanitizer` or `runtime error:` lines.

## 4. Coverage

Measured in the Linux development sandbox with GCC's `gcov` and `gcovr`
(`-DCMAKE_CXX_FLAGS="--coverage"`, run the unit tests, then
`gcovr -r . --filter src/ --exclude ".*third_party.*" --gcov-ignore-parse-errors=negative_hits.warn_once_per_file --txt`).
The same flow works with clang's `--coverage` / `llvm-cov gcov`.

| | Line coverage |
|---|---|
| **Core algorithm files** (shuffle, deck, feeder, settings, video session, series, filename parser, quality analyser, K-Means, spectrum, bars, EQ, BS2B, loudness, transitions, crossfade, tempo, key, energy, SHA-256, plugin manager, stream registry, FFT, track identity) | **94.7 %** (2249 / 2374 lines) |
| All of `src/core`, `src/series`, `src/video`, `src/visual` | **91 %** (4146 / 4534 lines) |

Handout target: more than 85 % on the core logic algorithms - met.

What is below 85 %, and why:

| File | Cover | Reason |
|---|---|---|
| `core/AudioOutput.cpp` | 11 % | the real sound-card backend; the tests use a recording sink instead |
| `series/MediaProbe.cpp` | 69 % | FFmpeg error paths for unreadable containers |
| `core/AudioDecoder.cpp` | 77 % | decoder error and odd-format paths |
| `core/PluginLoader.cpp` | 79 % | operating-system loader failure paths |
| `core/MediaMetadata.cpp` | 82 % | rare tag layouts |
| `core/ShuffleDatabase.cpp` | 82 % | SQLite failure paths |
| `core/InputStreamRegistry.cpp` | 83 % | percent-decoding corner cases |

Header-only classes (`IdleTimer`, `OverlayVisibility`, `RingBuffer`) have their own suites but do not appear in the per-file table. The Qt layer (`src/ui`), `MpvPlayer` and the Windows media-keys file are not in this figure: they are covered by the harness below and by hand.

Per-file table from the run:

```
core         AudioDecoder                 145 lines   77%
core         AudioEngine                  710 lines   93%
core         AudioOutput                   70 lines   11%
core         BS2B                          36 lines  100%
core         ContextDeck                  229 lines   95%
core         Crossfader                    28 lines   85%
core         Energy                        13 lines  100%
core         Equalizer                     62 lines  100%
core         Fft                           32 lines  100%
core         InputStreamRegistry           62 lines   83%
core         InputStreams                  55 lines   92%
core         KeyAnalyzer                   91 lines  100%
core         LibraryDatabase              374 lines   95%
core         LibraryScanner                73 lines   93%
core         LoudnessMeter                104 lines   98%
core         Lyrics                       151 lines   94%
core         MediaMetadata                162 lines   82%
core         PluginLoader                  77 lines   79%
core         PluginManager                 77 lines   98%
core         QueueFeeder                  143 lines   85%
core         SettingsStore                133 lines   90%
core         Sha256                        72 lines   98%
core         ShuffleDatabase              120 lines   82%
core         ShuffleEngine                 78 lines   92%
core         TempoAnalyzer                162 lines   97%
core         TextFold                      72 lines   86%
core         TrackAnalysisCache            48 lines   95%
core         TrackAnalyzer                 87 lines   98%
core         TrackIdentity                 18 lines  100%
core         TransitionPlanner             75 lines   96%
series       FilenameParser                74 lines   97%
series       MediaProbe                    46 lines   69%
series       QualityAnalyzer              178 lines   95%
series       SeriesCatalogue              111 lines   96%
series       SeriesLibrary                135 lines   97%
video        PlaybackStateStore            90 lines   85%
video        VideoSession                 120 lines   99%
visual       BarResampler                  28 lines  100%
visual       KMeans                       116 lines   92%
visual       SpectrumAnalyzer              77 lines   98%
```

## 5. Headless harness for the Qt layer - `tools/sandbox/ui/`

`ctl_test.cpp` drives the real controllers (player, library, video, series, settings,
plugins, OS media, window material) against fakes - a fast fake sound device, a fake video
backend, a fake media probe - with no window or hardware. It covers, among others:
shuffle persistence across a simulated restart, repeat/autoplay, queue editing, settings
round-trips, the spectrum data path, idle detection, video resume and next-episode, the
series scan, the plugin manager screen and how commands from a media key reach the
right controller.

`mpris_check.sh` starts the app as an MPRIS service on a private D-Bus session and drives
it with `busctl` the way a desktop widget or `playerctl` would (16 checks).
`ui_shot.cpp` renders screens for visual review. These need the Linux sandbox
(`tools/sandbox/README.md`); they are development aids, not part of `ctest`.

## 6. Checked by hand (needs Windows hardware)

- The video picture and the transparent controls window staying aligned while moving,
  resizing and going fullscreen.
- `GPU decode: d3d11va` on a real file, and CPU use on 4K60 (procedure in ADR 0006).
- Mica / Acrylic window materials.
- Media keys and Bluetooth headset buttons.
- The idle spectrum's smoothness on the real GPU.
