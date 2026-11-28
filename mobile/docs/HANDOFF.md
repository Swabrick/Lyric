# LYRIC MOBILE: HANDOFF (end of chat 1 -> start of chat 2)

> How to use: paste this whole file as the first message of the new chat, add the
> line "Continue from this handoff", and attach the files listed in section 12.
> At the end of every chat, ask for an updated copy of this file.

## 1. Working agreement (applies to every chat)

- Claude is the software engineer giving instructions and files. Brighton is the executor.
- Every terminal command goes in its own copy-paste block, with the shell named.
  Shells in use: **PowerShell** (Flutter, adb, git, Android cross-build with CMake)
  and **MSYS2 CLANG64** (desktop build, FFmpeg build, writing files with `cat > file <<'EOF'`).
- Instructions are complete: no step is skipped or assumed known.
- Nothing is assumed: versions, paths and results are confirmed with a check command
  or a screenshot before depending on them. Failures are diagnosed with evidence, not guesses.
- Move fast with small verified steps. Time estimates in the documents do not apply.
- The finished app UI must be very, very polished. The document illustrations are a guide, not the ceiling.
- Handoff files are produced only when Brighton asks.

## 2. The project

Lyric mobile (iOS and Android): a local-first music player with a signature audio engine,
built by porting the existing desktop engine. Spec set (Draft v1.1, 25 Nov 2026), documents
1 App Flow, 2 UI/UX Brief, 3 PRD, 4 TRD, 5 Backend Schema, 6 Implementation Plan.
Desktop source: the repo below (a snapshot zip, `lyric_source_code.zip`, was used for reading).

**Scope decisions (Brighton):** Android first (he owns an Android phone to test on). iOS later
(needs a Mac). Documented time estimates are ignored. Application ID: `com.booker.lyric`.
Defaults from PRD 1.1 are adopted: local-first, Flutter UI over the shared C++ core, dark theme only,
guest-first account/sync in Phase 2.

## 3. Machine and phone (verified)

- Windows 11 Pro 10.0.26300, 15.8 GB RAM, i7-10610U, Intel UHD graphics, about 200 GB free on C:.
- Git, CMake (PowerShell: 4.3.2 from WinLibs via winget), Ninja, Python 3.14, JDK 21 (Temurin),
  Node, winget. MSYS2 at `C:\msys64` (CLANG64 shell: cmake, ninja, clang++, make, sh, perl).
- Flutter 3.50.1 (stable, Dart 3.14.0) at `C:\dev\flutter` (shallow clone, on PATH).
- Android Studio 2026.2.2.10; SDK at `%LOCALAPPDATA%\Android\Sdk`: NDK **28.2.13676358**, CMake 4.1.2,
  Build-Tools 36.0.0, platform-tools (adb 37.0.1), only `platforms\android-37.0` installed (API 36 not installed; not needed so far).
- Phone: **Infinix Hot 30i, model X669**, Android 12 (API 31), XOS 10.6.0, Unisoc T606, arm64-v8a,
  about 3.86 GB RAM (about 0.9 GB free in use). adb serial **0989025347007034**.
- Native sources and outputs live OUTSIDE the repo in `C:\dev\lyric-native`:
  `src\ffmpeg-9.0.1`, `src\sqlite-amalgamation-3530400`, `src\googletest-1.17.0`,
  `out\ffmpeg-android-arm64-v8a` (static FFmpeg libs), `build\`, test audio `test.mp3` and `long.mp3`.

## 3b. Git state

- Repo: `C:\Users\Booker\Documents\Projects\Lyric`. Branch for all mobile work: **`mobile/main`**
  (created from `main`, which was 1 commit ahead of origin at the start). Desktop code and the root CMake are untouched.
- Commits so far on mobile/main: `f6aaab6` core cross-build + FFmpeg script + on-device tests,
  `72dda74` C interface + liblyric_engine, `78a9996` foreground service stage 1, then the Media3 service
  and the interruption work (committed/pushed at the end of chat 1; verify with `git log --oneline -8`).

## 4. Folder layout of the mobile work (all inside the Lyric repo)

```
mobile/
  core/                      CMake project (own CMakePresets.json: preset android-arm64-release)
    CMakeLists.txt           compiles src/core/*.cpp minus HttpInputStream, StreamLink, VideoQueue;
                             targets: lyric_core (static), lyric_core_tests, lyric_play, lyric_engine (shared)
    include/lyric_c.h        C interface (ABI version 1)
    src/lyric_c.cpp          C interface implementation over AudioEngine
    src/lyric_jni.cpp        JNI bridge for Kotlin (com.booker.lyric.NativeEngine)
    tools/lyric_play.cpp     command-line player used for the first on-device audio test
  third_party/scripts/build_ffmpeg_android.sh   minimal LGPL decode-only static FFmpeg 9.0.1 for arm64
  tools/sync_engine.ps1      rebuilds liblyric_engine.so and copies it into the Flutter app's jniLibs
  app/                       Flutter app (org com.booker, name lyric)
    lib/main.dart            engine spike screen (Play, Pause, Resume, Seek to 10 s, Stop)
    lib/engine/lyric_engine.dart   hand-written Dart FFI wrapper over the C interface
    lib/engine/file_probe.dart     reports whether the app can read a file
    android/app/src/main/kotlin/com/booker/lyric/
      MainActivity.kt        method channel "com.booker.lyric/playback": engine, nowPlaying, stopService
      NativeEngine.kt        JNI declarations
      EngineHolder.kt        owns the single engine for the process (shared by Flutter and the service)
      LyricPlayer.kt         Media3 SimpleBasePlayer adapter reading the engine
      PlaybackService.kt     Media3 MediaSessionService (adds the session with addSession), focus, noisy receiver
      AudioFocusController.kt  audio focus, ducking, headphone-unplug rules
    android/app/src/main/jniLibs/arm64-v8a/liblyric_engine.so   GENERATED, gitignored
  docs/                      HANDOFF.md lives here
build/mobile/android-arm64-release/   CMake output (gitignored)
```

## 5. Daily commands

Rebuild the engine and copy it into the app (PowerShell, repo root):
`powershell -ExecutionPolicy Bypass -File mobile\tools\sync_engine.ps1`

Run the app on the phone (PowerShell): `cd mobile\app` then `flutter run -d 0989025347007034`
(Kotlin or native changes need a full rerun, not hot reload; press `q` first to quit the old run).

Desktop baseline tests (MSYS2 CLANG64, repo root):
`cmake --build --preset windows-clang64-debug` then
`ctest --preset windows-clang64-debug --timeout 60 -j4` (782 tests, all pass, about 100 s).
Do NOT run `lyric_tests.exe` as one program (it appears to hang, output is buffered).

Core tests on the phone (PowerShell): build `lyric_core_tests` with
`cmake --build --preset android-arm64-release` in `mobile\core`, `adb push` it to `/data/local/tmp`,
run with `TMPDIR=/data/local/tmp` in the background writing to a results file.

Put a test song in the app's private storage (the app is debuggable):
`adb exec-in run-as com.booker.lyric dd of=files/NAME.mp3 < C:\path\file.mp3` (run through `cmd /c`).
Note: this drops the last partial block (harmless for tests, not for real files).

## 6. What is built and verified (evidence)

| Item | Result |
|---|---|
| Desktop tests before any mobile change | 782 of 782 pass (ctest, about 100 s) |
| Shared core cross-built for Android arm64 (NDK 28.2) | compiled with zero changes to desktop code |
| Core unit tests on the Infinix | 617 tests, 90 suites, all pass (about 175 s) |
| FFmpeg 9.0.1 LGPL-only, decode-only, static arm64 | CONFIG_GPL 0, NONFREE 0, VERSION3 0; libs about 4.4 MB total |
| lyric_play CLI on the phone | sound OK, 0 starvations, device buffer 80 ms, estimated latency 232 ms |
| liblyric_engine.so | exports exactly the lyric_* C functions (14 including lyric_set_volume) |
| Flutter app calls engine over FFI | works; first lyric_play_uri 18 to 134 ms (debug build) |
| Background playback, screen off, USB connected, debug build | 3 minutes, 0 underruns, no gaps |
| Media3 notification, lock-screen player, notification pause/play | works (needs addSession) |
| Interruptions (Brighton's report): other app, call, deliberate pause not resumed, wired earphone unplug | all pass |

## 7. Decisions and deviations from the documents

- Desktop files are NOT moved (the plan says restructure the repo for a shared core); the mobile CMake compiles `src/core` in place.
- FFmpeg is built **static** (TRD says dynamic libs for LGPL). Revisit before release; keep the licence scan gate.
- Plugin sources (PluginLoader, PluginManager) still compile into the Android core (POSIX branch); the
  tests that need the plugin fixture (AudioEngineDspControlTest) and Http/StreamLink/VideoQueue tests are excluded.
- Engine is shared: `EngineHolder` creates it once for the process, never destroyed (avoids dangling pointers if the service stops).
- Dart FFI wrapper is hand-written (TRD wants ffigen in CI). Dart calls the engine from the UI isolate for now (TRD wants a worker isolate).
- Audio focus is driven by polling the engine state every 250 ms (a short overlap on start). The proper design routes all play commands through the service.
- minSdk 29 (Android 10), set in `android/app/build.gradle.kts`. Media3 1.11.1.

## 8. Lessons learned (do not repeat)

- Apps cannot read `/data/local/tmp` or files `adb` placed in `Android/data`; use `run-as` + `dd` into the app's private files dir.
- `adb shell "..."` from PowerShell breaks on parentheses in single quotes; keep commands simple.
- `sdkmanager --install platforms;android-36` failed ("package not found"); use Android Studio's SDK Manager.
- Media3: with no MediaController binding, `onGetSession` is never called, so call `addSession(session)` in `onCreate`; otherwise no notification and no foreground state.
- `lyric_play_uri` returns success even if the file cannot be opened (the open happens on another thread). A failed open shows as `state=finished`, duration 0.
- Debug builds print "Skipped N frames" and are not valid for performance numbers; measure in profile or release mode.
- Red `AndroidRuntime` / `DatabaseUtils` errors from `com.miui.*` or `com.transsion.*` in logcat are other apps, not ours.
- The last `adb logcat -d -s LyricFocus LyricService` after the interruption tests printed nothing, so the focus decisions were not
  confirmed from the log; the pass results come from Brighton's observations. Re-check with `adb logcat -d | Select-String "LyricFocus"`.

## 9. Known gaps / technical debt (in priority order for the next chat)

1. Open-failure reporting: add an error code/event so the UI can say "could not open this song" (C interface + events, TRD 7.2).
2. Real library: MediaStore scan (needs READ_EXTERNAL_STORAGE on API 31, READ_MEDIA_AUDIO on 33+), IScanSource, content fingerprints,
   database migration (uuid, fingerprint, uri, source columns), WP-1.1 to 1.3 in document 6. Plan: raw file paths from MediaStore first
   (allowed with the permission on Android 11+), then SAF/tree URIs through file descriptors.
3. Queue, persistent shuffle, restore-after-kill, playlists, Liked through the C interface (events instead of polling).
4. Design system and screens (documents 1 and 2, S-01 to S-24): this is where the "very polished" requirement bites.
5. Remaining gate G0 items (TRD section 14): SP-04 FFI/isolate numbers (paged query of 50,000 songs, command p95 under 2 ms),
   SP-08 accessibility of custom controls (TalkBack), SP-05 full interruption matrix incl. Bluetooth, Android 17 hardening test (needs an API 37 emulator;
   the emulator and hypervisor driver are not installed), SP-02 16 KB alignment check and size, SP-03 60-minute screen-off test and unplugged battery run on a release build.
6. Strip `liblyric_engine.so` (currently about 21 MB with symbols) and set abiFilters (arm64-v8a only) before release builds.
7. Revisit shared FFmpeg for LGPL, ffigen, worker isolate, service-routed commands, licence scan in CI.
8. Check whether the desktop build prints the same MP3 "Could not update timestamps for skipped/discarded samples" FFmpeg warnings (harmless in playback so far).

## 10. Next step to start with (suggested)

1. In the new chat: run `git log --oneline -8` and `git status --short` to confirm the repo matches section 3b.
2. Implement open-failure reporting (item 1), then start the library scan slice (item 2) with a tiny test screen listing real songs from the phone and playing one.
3. Then begin the design system and first real screens.

## 11. Open questions

- Developer accounts (personal vs organisation) and the Play 12-tester rule (PRD Q-02), not needed yet.
- Mac access for iOS later (not available now).
- Whether to keep the plugin sources compiled into the Android core or exclude them with a build switch (LYRIC_PLUGINS) before release.

## 12. Files to attach in the new chat

- This handoff (pasted as text).
- The six PDFs (Lyric_Mobile_01 to 06) if you want Claude to read them again; the key decisions are summarised above.
- `mobile-snapshot.zip` (made with `git archive`, contains only the committed `mobile/` folder, no build output) so Claude can read the real code.
- A screenshot of `git log --oneline -8` and `git status --short`.
