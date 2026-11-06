# Sandbox verification tools

These let an assistant (or you, on Linux) compile and exercise Lyric **without Windows**: the engine tests, the real
QML screens rendered to PNG, and scripted mouse/keyboard runs against the real controllers. They are NOT part of the
product build and nothing in `src/` depends on them.

## What can and cannot be verified here
| Can | Cannot |
|---|---|
| Engine + library unit tests (GoogleTest) | Windows build (clang/MSYS2), DLL deployment |
| Windows-like timer behaviour (`core/coarse.c`) | Real sound output (WASAPI), clicks/pops, latency |
| Real QML screens rendered offscreen, compared to the mockups | Qt newer than the distro's (6.4.2): `MultiEffect` (6.5+), DWM backdrop |
| Scripted clicks/typing through the real UI + engine | Native dialogs, drag-and-drop from Explorer |
| AddressSanitizer / UBSan runs | libmpv video (unless `libmpv-dev` is installed) |

## One-time setup
```bash
bash tools/sandbox/setup.sh
export LYRIC_SRC=/path/to/Lyric          # the project root
```

## Engine / unit tests (all 296)
```bash
cmake -S tools/sandbox/core -B /tmp/core -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build /tmp/core            # one background command if it takes > ~4 min (the tool limit is 300 s)
/tmp/core/lt                        # or  --gtest_filter='AudioEngine*'
```
Windows-style 15.6 ms timer granularity (catches tests that only pass with accurate sleeps):
```bash
gcc -shared -fPIC -O2 tools/sandbox/core/coarse.c -o /tmp/coarse.so -ldl
LD_PRELOAD=/tmp/coarse.so /tmp/core/lt --gtest_filter='AudioEngine*'
```
Sanitizers: add `-DCMAKE_CXX_FLAGS="-fsanitize=address,undefined -fno-omit-frame-pointer"` to a second build dir.

## Stream helper pool (python + a stub yt_dlp, no network)
A small standalone Qt program checks `YtWorkerPool` against a stub `yt_dlp` module: warm look-ups, parallel look-ups on two helpers,
YouTube-side errors, a helper that dies, a stuck look-up, and "no yt_dlp anywhere" falling back. See `tools/sandbox/ytworker/`
(`cmake -S tools/sandbox/ytworker -B /tmp/wk -G Ninja && cmake --build /tmp/wk && PYTHONPATH=tools/sandbox/ytworker/stub /tmp/wk/wk`).

## UI harnesses (real QML module + real PlayerController/LibraryController + real engine with a fake sound device)
```bash
cmake -S tools/sandbox/ui -B /tmp/ui_lib_shot -G Ninja -DHARNESS=lib_shot && cmake --build /tmp/ui_lib_shot
/tmp/ui_lib_shot/lyric /tmp/out.png library overview        # args: out.png  page  [filter] [query] [detail] [w] [h]
```
| Harness | What it does |
|---|---|
| `np_shot` / `np_interact` | Home / Now Playing with a generated tagged album (cover art, synced lyrics): render, then play/pause/seek/volume/next/previous/queue-click |
| `lib_shot` / `lib_interact` | Builds a library, scans it, renders Library/Search/Playlists/album pages; interaction run covers scan, album open+play, search, right-click menu, likes, playlists, settings |
`media.hpp` generates tagged WAVs with embedded PNG covers and `.lrc` files. Compare renders to the mockups by cropping
the mockup monitor screen `(241,61,1458,755)` and stacking both at the same scale.

## Rules that save time
* The sandbox has ONE CPU core: do not "stress test" with many parallel processes (it only produces starvation timeouts).
* Commands over 300 s are killed: build/run long things in the background and write to a file, then `sleep`/`cat`.
* In harness clicks use window coordinates at 1217x694 (the mockups' scale); menu items are 34 px apart, 6 px padding.
