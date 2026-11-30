# LYRIC MOBILE: HANDOFF (end of chat 2 -> start of chat 3)

> How to use: paste this whole file as the first message of the new chat, add the line
> "Continue from this handoff", and attach the files listed in section 13.
> At the end of every chat, ask for an updated copy of this file.
> This replaces the chat 1 handoff. Everything in it is current as of 30 Nov 2026.

## 1. Working agreement (applies to every chat)

- Claude is the software engineer giving instructions and files. Brighton is the executor.
- Every terminal command goes in its own copy-paste block, with the shell named.
  Shells in use: **PowerShell** (Flutter, adb, git, Android cross-build with CMake, unzipping)
  and **MSYS2 CLANG64** (desktop build and tests, FFmpeg build, writing files with `cat > file <<'EOF'`).
- Instructions are complete: no step is skipped or assumed known.
- Nothing is assumed: versions, paths and results are confirmed with a check command or a screenshot
  before depending on them. Failures are diagnosed with evidence, not guesses. Claude tests its own
  fixes before sending them (see section 9, "How Claude verifies code").
- Move fast with small verified steps. Time estimates in the documents do not apply.
- The finished app UI must be very, very polished. Brighton is a perfectionist: details matter
  (example: the notification title must change at the same moment as the sound, not a second later).
  The document illustrations are a guide, not the ceiling.
- Brighton expects Claude to FIX problems it finds, including in the desktop code, with proof.
  Claude must also own its own mistakes plainly (two of its fixes were wrong first time this chat).
- Handoff files are produced only when Brighton asks.

### Delivery format that works (use it every time)
1. Claude builds the changed files in its sandbox and sends them as ONE zip with repo-relative paths
   (`mobile/...` or `src/core/...`). Brighton downloads it (Downloads folder).
2. PowerShell, from the REPO ROOT: `Expand-Archive -Path "$env:USERPROFILE\Downloads\<zip>" -DestinationPath . -Force`
3. If native C++ changed, stamp the files (zip times come from Claude's sandbox clock and can look OLDER than the
   last build, which makes ninja say "no work to do"):
   `Get-ChildItem mobile\core\src\*.cpp, mobile\core\src\*.hpp, mobile\core\include\*.h | ForEach-Object { $_.LastWriteTime = Get-Date }`
4. `git status --short -uall` and compare with the exact list of files Claude says should show.
5. Build and run, report results, then commit with `git add <paths>` from the repo root.
Gradle and Flutter hash file contents, so the timestamp problem only affects the native build.

## 2. The project

Lyric mobile (iOS and Android): a local-first music player with a signature audio engine, built by porting
the existing desktop engine. Spec set (Draft v1.1, 25 Nov 2026): 1 App Flow, 2 UI/UX Brief, 3 PRD, 4 TRD,
5 Backend Schema, 6 Implementation Plan. Desktop source: the repo below.

**Scope decisions (Brighton):** Android first (he owns an Android phone). iOS later (needs a Mac).
Documented time estimates are ignored. Application ID: `com.booker.lyric`. Defaults from PRD 1.1:
local-first, Flutter UI over the shared C++ core, dark theme only, guest-first account/sync in Phase 2.

## 3. Machine and phone (verified)

- Windows 11 Pro, 15.8 GB RAM, i7-10610U, Intel UHD graphics, about 200 GB free on C:.
- Git, CMake (PowerShell: 4.3.2 from WinLibs via winget), Ninja, Python 3.14, JDK 21 (Temurin), Node, winget.
  MSYS2 at `C:\msys64` (CLANG64 shell: cmake, ninja, clang++, make, sh, perl).
- Flutter 3.50.1 (stable, Dart 3.14.0) at `C:\dev\flutter`. Android Studio 2026.2.2.10; SDK at
  `%LOCALAPPDATA%\Android\Sdk`: NDK **28.2.13676358**, CMake 4.1.2, Build-Tools 36.0.0, platform-tools (adb 37.0.1),
  `platforms\android-37.0` only.
- Phone: **Infinix Hot 30i, model X669**, Android 12 (API 31), XOS 10.6.0, Unisoc T606, arm64-v8a, about 3.86 GB RAM.
  adb serial **0989025347007034**. This is a LOW-END class device: its numbers are the budget to beat.
- Native sources and outputs live OUTSIDE the repo in `C:\dev\lyric-native`: `src\ffmpeg-9.0.1`,
  `src\sqlite-amalgamation-3530400`, `src\googletest-1.17.0`, `out\ffmpeg-android-arm64-v8a`, `build\`,
  test audio `test.mp3` and `long.mp3`.
- Test files on the phone (app private storage, `files/`): `long.mp3`, `test.mp3`, `corrupt.mp3` (text named .mp3).
  The phone also holds Brighton's real library: 1294 songs, mostly YouTube-style downloads in a "YMusic" folder, plus
  short sound effects and voice clips (0:04 to 0:07) under Download that have no tags.

## 3b. Git state

- Repo: `C:\Users\Booker\Documents\Projects\Lyric`. Branch for all mobile work: **`mobile/main`**
  (from `main`). Remote: github.com/Swabrick/Lyric. Desktop code is untouched EXCEPT three proven fixes (section 8).
- Commits this chat, newest last (all pushed): library scan and core library slices (hashes: check the log),
  `865549e` library queue + decode probe, `d470a5c` desktop fix ShuffleDatabase, `5f01d03` notification Next/Previous +
  fast polling, `2b48b91` desktop fix QueueFeeder (+2 tests). Earlier: `6c0d65e` failed-open reporting, `26b7bdf`, `ee894d9`.
- FIRST THING in the new chat: `git log --oneline -12` and `git status --short -uall` (repo root) and compare.
- The desktop fixes live on `mobile/main`, not on `main`. Cherry-pick `d470a5c` and `2b48b91` to `main` later.
- Git warns "LF will be replaced by CRLF" for some files: harmless (autocrlf). `tests/core/QueueFeederTest.cpp` has
  mixed line endings in the repo: edit it byte-for-byte, do not normalise it.

## 4. Folder layout of the mobile work (inside the Lyric repo)

```
mobile/
  core/                       CMake project (CMakePresets.json: preset android-arm64-release)
    CMakeLists.txt            compiles src/core/*.cpp minus HttpInputStream, StreamLink, VideoQueue;
                              targets lyric_core (static), lyric_core_tests, lyric_play, lyric_engine (shared:
                              src/lyric_c.cpp, src/lyric_jni.cpp, src/library_scan.cpp)
    include/lyric_c.h         C interface (ABI version 1, additive changes only)
    src/lyric_c.cpp           C interface over AudioEngine + LibraryDatabase (see section 6)
    src/lyric_jni.cpp         JNI bridge (com.booker.lyric.NativeEngine); paths and titles cross as UTF-8 byte arrays
    src/library_scan.hpp/.cpp scan a file listing into the library DB; page and current-track JSON
    tools/lyric_play.cpp      command-line player
  third_party/scripts/build_ffmpeg_android.sh   minimal LGPL decode-only static FFmpeg 9.0.1 for arm64
  tools/sync_engine.ps1       rebuilds liblyric_engine.so and copies it into the Flutter app's jniLibs
  app/                        Flutter app (org com.booker, name lyric)
    lib/main.dart             spike screen: Play/Pause/Resume/Seek/Stop, failure tests, buttons to the two test screens
    lib/engine/lyric_engine.dart   hand-written Dart FFI wrapper over the C interface
    lib/engine/file_probe.dart
    lib/library/device_library.dart        MediaStore channel calls, DeviceSong, ScanSummary, AudioAccess
    lib/library/library_test_screen.dart   lists MediaStore songs, plays one (single-file context)
    lib/library/core_library_screen.dart   scan into core DB, paged list from DB, queue player bar (Prev/Play/Next)
    android/app/src/main/AndroidManifest.xml      adds READ_EXTERNAL_STORAGE (max SDK 32) and READ_MEDIA_AUDIO
    android/app/src/main/kotlin/com/booker/lyric/
      MainActivity.kt        method channel "com.booker.lyric/playback": engine (also opens library.db), nowPlaying,
                             stopService, audioPermissionStatus, requestAudioPermission, openAppSettings,
                             scanMediaStore, libraryScan
      MediaScanner.kt        MediaStore query; scanIntoLibrary packs paths as UTF-8 bytes for the core
      NativeEngine.kt        JNI declarations
      EngineHolder.kt, AudioFocusController.kt, PlaybackService.kt (unchanged this chat)
      LyricPlayer.kt         Media3 SimpleBasePlayer adapter: metadata from the core, sliding 3-item window so the
                             notification shows Next/Previous, fast polling (see section 7)
    android/app/src/main/jniLibs/arm64-v8a/liblyric_engine.so   GENERATED, gitignored
  docs/                       HANDOFF.md lives here
```

## 5. Daily commands

Rebuild the engine and copy it into the app (PowerShell, repo root):
`powershell -ExecutionPolicy Bypass -File mobile\tools\sync_engine.ps1`
Verify new C functions are really in the library:
`& "$env:LOCALAPPDATA\Android\Sdk\ndk\28.2.13676358\toolchains\llvm\prebuilt\windows-x86_64\bin\llvm-nm.exe" -D mobile\app\android\app\src\main\jniLibs\arm64-v8a\liblyric_engine.so | Select-String "lyric_<name>"`

Run the app (PowerShell): `cd mobile\app` then `flutter run --profile -d 0989025347007034`
(use `--profile` for anything about speed or smoothness; debug builds are not valid for performance).
`flutter run` leaves the shell inside `mobile\app`: ALWAYS `cd C:\Users\Booker\Documents\Projects\Lyric` before `git add`
or any relative path.

Desktop tests (MSYS2 CLANG64, repo root `cd /c/Users/Booker/Documents/Projects/Lyric`):
`cmake --build --preset windows-clang64-debug` then `ctest --preset windows-clang64-debug --timeout 60 -j4`
(782 tests, about 108 s when the machine is quiet). Never run `lyric_tests.exe` as one program.
Reading ctest output: in `587/782 Test #339: Name ... Passed`, 587 is the finishing ORDER and #339 is the test ID;
the failure summary lists IDs. Find a test by ID: `ctest --preset windows-clang64-debug -N | grep "#587"`.
Re-run only failures, one at a time: `ctest --preset windows-clang64-debug --rerun-failed --timeout 120`.
Filter: `ctest ... -R QueueFeeder`.

Core tests on the phone (PowerShell): build `lyric_core_tests` with `cmake --build --preset android-arm64-release` in
`mobile\core`, `adb push` to `/data/local/tmp`, run with `TMPDIR=/data/local/tmp` in the background to a results file.

Put a test song in the app's private storage: `adb exec-in run-as com.booker.lyric dd of=files/NAME.mp3 < C:\path\file.mp3`
(through `cmd /c`; drops the last partial block, fine for tests).
Make the corrupt test file: `Set-Content -Path "$env:TEMP\corrupt.mp3" -Value ("not audio " * 500)` then
`cmd /c "adb -s 0989025347007034 exec-in run-as com.booker.lyric dd of=files/corrupt.mp3 < %TEMP%\corrupt.mp3"`.
Make a handoff snapshot for Claude: `git archive --format=zip -o mobile-snapshot.zip HEAD mobile` (repo root).

## 6. What is built and verified (evidence, all on the Infinix unless stated)

| Item | Result |
|---|---|
| Desktop tests, full suite (with the 3 desktop fixes) | 782 of 782 pass (108 s). One later run had 3 failures: see section 10 |
| Core cross-built for Android arm64; FFmpeg 9.0.1 LGPL decode-only static | tests: 617 on device pass; libs about 4.4 MB |
| Open failure reporting | missing file refused at once (LYRIC_ERR_OPEN); corrupt file refused at once (LYRIC_ERR_DECODE) by a decode probe; current song keeps playing; async detection kept as a fallback (LYRIC_STATE_ERROR) |
| MediaStore scan + permission flow | 1293/1294 songs listed in 119 to 328 ms; first 200 files readable by raw path (200 of 200) |
| Core library DB scan | 1294 songs added in 27.7 s core time (about 21 ms per song, 0 unreadable); rescan 16 ms (1294 unchanged); one 200-row page read 9.7 ms (debug build) |
| Scrolling the DB-backed list | smooth in profile mode |
| Queue (play library from a tapped song) | gapless auto-advance, Next, Previous with the 3 s rule, "song N of M", works with screen off |
| Notification / lock screen | Previous, Play/Pause, Next with correct title; works; headset single/double/triple press passed |
| Title changes with the sound | polling 40 ms for 1.5 s after a command and through the last 4 s of each song; Brighton confirmed "faster" |
| Interruptions (chat 1) | other app, call, deliberate pause, wired unplug: pass |

### C interface now (lyric_c.h, ABI 1)
Engine: `lyric_create/destroy`, `lyric_play_uri` (probe, then `playOrder({path})`: replaces the queue), `lyric_pause/resume/stop`,
`lyric_seek_ms`, `lyric_set_volume`, `lyric_get_state/position_ms/duration_ms/starvations`, `lyric_get_error_code`, `lyric_last_error`
(thread_local copy). States: IDLE 0, PLAYING 1, PAUSED 2, FINISHED 3, ERROR 4. Errors: OK 0, ARGUMENT 1, PREPARE 2, START 3,
INTERNAL 4, OPEN 5, DECODE 6, BUSY 7.
Queue: `lyric_play_library(start_path)` (whole library in library order from that song, via `playOrder`), `lyric_next`,
`lyric_previous`, `lyric_current_track_json` ({path,id,title,artist,album,durationMs,queueIndex,queueCount}).
Library: `lyric_library_open`, `lyric_library_count`, `lyric_library_scan` (listing in, counts out; NEVER deletes: missing songs are
only counted), `lyric_library_scan_cancel/processed/total/running`, `lyric_library_page_json(offset,limit)`, `lyric_string_free`.
`lyric_engine` struct holds: AudioEngine, LibraryDatabase (library.db in app files), the play context (vector of paths + index map),
error state, scan progress atomics.

## 7. Decisions and deviations from the documents

- Desktop files are NOT moved; the mobile CMake compiles `src/core` in place. Desktop code changes only for proven bug fixes.
- FFmpeg built **static** (TRD says dynamic). Revisit before release; keep the licence scan gate.
- Plugin sources still compile into the Android core; tests needing the plugin fixture and Http/StreamLink/VideoQueue are excluded.
- Engine is shared: `EngineHolder` creates it once, never destroyed.
- Dart FFI wrapper is hand-written (TRD wants ffigen). Dart calls the engine from the UI isolate (TRD wants a worker isolate).
  Library pages are read synchronously in the UI isolate (about 10 ms debug): fine at 1294 songs, move to a worker isolate later.
- UI state is POLLED (Dart screen and Kotlin LyricPlayer), not event-driven (TRD wants events). Polling is adaptive: slow normally,
  40 to 50 ms when a change is expected. Revisit with a proper `TrackChanged` event.
- minSdk 29, Media3 1.11.1, target API 36.
- Scan: the core reads tags itself (`readMetadata`); MediaStore supplies only path, size and modified time. Scan never deletes
  (PRD FR-LB-04: songs go "unavailable"; that needs the `available` column from the migration, still to do).
- Paths cross JNI as UTF-8 BYTE ARRAYS, never jstring (modified UTF-8 breaks emoji). OLD DEBT: `NativeEngine.play(handle, path: String)`
  still uses jstring; Dart uses FFI so it is not hit today. Fix it or delete it.
- Media3 Next/Previous: the player reports a sliding window (placeholder "previous", the current song, placeholder "next") built from
  `queueIndex/queueCount`; `handleSeek` routes target index below/above the current to `previous`/`next`. With shuffle this must change
  (section 11): has-next/has-previous must come from the feeder and history, not from an index.
- Single-file play replaces the whole queue (`playOrder`); it does not carry on into an older queue.
- Probe before play: `canDecode` runs the engine's own `AudioDecoder` for one block of samples (cost: one file open; measure against the
  350 ms low-end tap-to-sound budget).
- Hide-short-audio idea (not built): the library contains many 4 to 7 s clips with no tags; PRD has no rule. Suggest a setting, default
  hide under about 30 s, decided with Brighton when Settings is built.

## 8. Desktop fixes made this chat (each proven, each committed)

1. `src/core/ShuffleDatabase.cpp` `saveDeck`: it deleted the old deck in an auto-committed statement BEFORE its transaction, so a failure
   left an empty deck. Now one atomic step. First version used BEGIN IMMEDIATE and BROKE when a transaction was already open (a real
   desktop test failed); final version uses SAVEPOINT / RELEASE / ROLLBACK TO, which nests. Commit `d470a5c`. Tested against real SQLite.
2. `src/core/QueueFeeder.cpp` `refreshMembers`: in an in-order context the cursor was an index, so songs removed or inserted before it
   made the next song skipped or repeated. Now re-anchors on the last handed-out song. Commit `2b48b91`, plus two new tests in
   `tests/core/QueueFeederTest.cpp` (fail on the old code, pass on the fix).
3. Reviewed, no change: `PlayHistory.cpp` clean. Notes on `ContextDeck.cpp`: `sync()` with an EMPTY member list deletes the whole deck
   (all history): the mobile layer must never call it with an empty or partial list. Decks key songs by PATH: the mobile plan needs
   content fingerprints (TRD 8.2). `QueueFeeder::setShuffle(false)` during autoplay leaves the feeder walking the library list from a
   stale index: not changed (desktop UI may rely on it); handle in the mobile layer.

## 9. Lessons learned (do not repeat)

Old (chat 1): apps cannot read `/data/local/tmp`; use `run-as` + `dd`. `adb shell "..."` from PowerShell breaks on parentheses in quotes.
`sdkmanager` for android-36 failed: use Android Studio. Media3: call `addSession` in `onCreate` or no notification. `lyric_play_uri` returns
success before the file is opened (now guarded by the probe). Debug builds are not valid for performance. Red `com.miui.*` /
`com.transsion.*` errors in logcat are other apps.

New (chat 2):
- **Run from the repo root.** `flutter run` leaves the shell in `mobile\app`; `git add mobile` there silently stages nothing, and a
  relative `Copy-Item` fails with "could not find a part of the path".
- `git status --short` shows a NEW FOLDER as one `??` line; use `-uall` to list the files.
- Expand-Archive keeps zip times (see section 1, step 3). Symptom: `ninja: no work to do` and `llvm-nm` printing nothing for new symbols.
- A Dart app that looks up a native symbol that is not in the .so fails at startup with "Failed to lookup symbol": the engine rebuild
  did not happen.
- `adb logcat -d -s TAG` prints nothing on this phone; use `adb logcat -d | Select-String TAG`.
- Android `GetStringUTFChars` / `NewStringUTF` use modified UTF-8: emoji in paths or titles get mangled. Use byte arrays.
- `playNow` plays a file then CARRIES ON WITH THE EXISTING QUEUE. A corrupt file tapped during queue playback was skipped and the next
  queued song played ("acts like Next"). Use `playOrder` to replace, and probe first.
- `TransportSnapshot::trackSerial` resets to 0 when the engine `start()`s (markers are cleared), so a before/after serial comparison
  is NOT a safe "did a new track become audible" test. The desktop uses `serial != 0 && serial != lastSerial`. Path comparison against the
  context also works.
- SQLite: `BEGIN` fails inside an open transaction (error is easy to ignore); use SAVEPOINT. A `DELETE` outside the transaction that
  follows loses data on failure.
- Media3 `SimpleBasePlayer` only offers Next/Previous when the playlist has neighbours: model a window with placeholders.
- ctest `-j4` can fail tests that share fixed temp files or are time-sensitive under load (section 10). Re-run failures serially before
  suspecting code.
- Brighton may attach files whose content is not loaded into Claude's context: Claude must open them with the file tools (read the
  file-reading skill first).

### How Claude verifies code (works, keep doing it)
Claude has no Dart, Kotlin or NDK in its sandbox. It CAN: syntax-check the C++ with `g++ -fsyntax-only` against stub headers and the real
uploaded headers (a stub `jni.h` and a stub `AudioEngine.hpp` were used); build real SQLite from `npm pack better-sqlite3`
(`package/deps/sqlite3/sqlite3.{c,h}`, network allows npmjs) and compile the desktop `ContextDeck.cpp`, `QueueFeeder.cpp`,
`ShuffleDatabase.cpp` with it; run tests with a tiny gtest stand-in; inject failures with SQLite triggers. It needs a stand-in for
`Lyric/core/SqliteTransaction.hpp` unless Brighton attaches the real one. Kotlin and Dart are reviewed by reading only: first `flutter run`
is the real test, so Brighton must paste build errors in full.

## 10. Known gaps / technical debt (priority order for the next chat)

1. **Persistent shuffle + a real queue controller** (section 11): the next slice.
2. **Database migration** (TRD 8.2): `fingerprint`, `uuid`, `source_id`, `available` columns; `sources` table; deck keyed by fingerprint;
   unavailable songs instead of lost songs; guard `ContextDeck::sync`. Needs `LibraryDatabase.cpp` changes (desktop file: keep additive,
   run the desktop suite).
3. Restore after kill (FR-PB-07): save queue context, current song, position, shuffle/repeat; restore paused, never auto-play.
4. Events instead of polling (TRD 7.2); worker isolate for FFI (TRD 4); library pages off the UI isolate.
5. Up Next / queue screen: needs `engine.upcomingPaths()`, history (PlayHistory), edit rows (move/remove, locked "mixed ahead" rows: the
   desktop `syncQueue` marks the first `upcoming - queuedPaths` rows as not editable).
6. Playlists, Liked (via C interface), recents, search.
7. Design system and screens (documents 1 and 2, S-01 to S-24): where "very polished" bites. Hide-short-audio setting.
8. Scan speed: 21 ms per song on the T606; the TRD's two worker threads would roughly halve it. 5000 songs is about 107 s now (budget 150 s
   low-end, 90 s mid-range).
9. Remaining gate G0 items (TRD 14): SP-04 FFI/isolate numbers, SP-08 TalkBack accessibility, SP-05 full interruption matrix incl. Bluetooth,
   Android 17 hardening test (needs an API 37 emulator), SP-02 16 KB alignment and size, SP-03 60-minute screen-off and battery on release.
10. Strip `liblyric_engine.so` (about 21 MB with symbols), set abiFilters (arm64-v8a only) before release builds.
11. Revisit shared FFmpeg for LGPL, ffigen, service-routed commands, licence scan in CI.
12. Fix or delete the jstring `NativeEngine.play`.
13. **Flaky desktop tests under `-j4`:** `AudioEngineTransitionSmoothnessTest` (IDs 687, 688) share fixed files
    `C:\msys64\tmp\lyric_smooth_a.wav` and `_b.wav`, so parallel runs delete each other's files (error "in remove ... being used by another
    process"); `InputStreamTest.FileStreamBehavesLikeTheMemoryStream` (ID 587) timed out under load. All three pass when run serially.
    Fix would be unique temp names per test: needs `tests/core/AudioEngineTransitionSmoothnessTest.cpp` and `InputStreamTest.cpp`.
14. Cherry-pick the desktop fixes to `main`.
15. Check whether the desktop build prints the same MP3 "Could not update timestamps" FFmpeg warnings (harmless in playback so far).
16. The core library screen loads the whole library into the queue on tap (`allTracks(1000000)`): fine at 1294 songs, needs a paths-only
    query and incremental filling at 50,000 songs (this is replaced by the feeder design below).

## 11. NEXT SLICE: persistent shuffle and the queue controller (design from reading the desktop PlayerController)

Brighton attached `PlayerController.hpp/.cpp` (src/ui, Qt, 1270 lines), `ContextDeck`, `QueueFeeder`, `PlayHistory`. What the desktop does,
which the mobile `QueueController` should reproduce WITHOUT Qt:

- **One tick loop** (desktop: 16 ms timer; `refresh()`): read `engine.snapshot()`. If `trackSerial != 0 && != lastSerial`: a new song became
  audible: `onTrackChanged`. Every ~64 ms or right after a track change: `topUp()` then sync the Up Next list.
- **topUp:** keeps the engine queue at `kLookahead = 16` songs. `want = feeder.lookahead(16)` (1 when repeat-one); `have =
  engine.upcomingPaths().size()`; asks `feeder.take(needed, currentPath)` (up to 8 rounds, because explicit songs can be skipped and
  must be replaced), `engine.enqueue(path)` each.
- **onTrackChanged(newPath):** if the left song is not suppressed and differs: `history.push(left)`; `currentPath = newPath`;
  `feeder.trackStarted(newPath)` (this is what marks a shuffled song as HEARD); log play record; update tags/art/lyrics.
- **playContext(key, paths, startRow, shuffleMode):** `feeder.setContext(key, paths, startRow, shuffle)`, `first = feeder.firstTrack()`,
  `order = [first] + feeder.take(lookahead-1, first)`, `history.clear()`, `engine.playOrder(order)`.
- **next:** `engine.skipToNext()` only.
- **previous:** if position > 3 s or history empty: `engine.seek(0)`. Else `order = [history.popLast(), current] + engine.upcomingPaths()`,
  set `suppressHistoryPush = true` (the song we leave is ahead of us, not behind), `engine.playOrder(order)`.
- **setShuffle(on):** songs already mixed in (`upcoming.size() - queuedPaths().size()` first entries) are `feeder.dropped()` (they will be
  heard anyway); `feeder.discardPending()`; `engine.clearQueue()`; `feeder.setShuffle(on, currentPath)`; `topUp()`.
- **setRepeat:** `feeder.setRepeat(mode)` then rebuildQueue (same drop/discard/clear/topUp sequence).
- **playQueueRow(row)** (jump in the list): a played row goes back through `history.rewindTo`; an upcoming row in a SHUFFLED context:
  `feeder.discardPending()`, `feeder.dropped(chosen)`, `engine.playOrder({chosen})` and the tick refills; in an ORDERED context the jumped-over
  songs are pushed to history.
- **Deck persistence:** `ContextDeck(dbPath)` is its own SQLite file (WAL). Desktop `setShuffleStore(path)` must be called before a context runs.
  Mobile plan: `shuffle.db` in the app files dir.
- Engine API the controller needs (all exist in `AudioEngine`): `snapshot()`, `upcomingPaths()`, `queuedPaths()`, `enqueue`, `clearQueue`,
  `playOrder`, `skipToNext`, `isRunning`, `seek`, plus `insertQueued/moveQueued/removeQueued` for the editable part of the queue.

Mobile design decisions to make in chat 3 (proposal):
- `QueueController` in `mobile/core/src/queue_controller.{hpp,cpp}`: owns `ContextDeck`, `QueueFeeder`, `PlayHistory`, runs its OWN
  `std::thread` (not the UI), ticking about 50 ms while playing and 250 ms idle, with a mutex shared with the `lyric_*` calls. The service must
  keep topping up with the UI closed.
- New C API: `lyric_play_library(start_path, shuffle)`, `lyric_set_shuffle`, `lyric_set_repeat`, `lyric_queue_json` (history + current + upcoming,
  editable flags), `lyric_queue_remove/move`. Replace the current `context`/`contextIndex` vector in `lyric_engine`; the "did anything play"
  error detection must use the feeder's context (or serial) instead.
- `lyric_current_track_json` should report `hasNext` / `hasPrevious` (from upcoming and history) instead of queueIndex/queueCount, and LyricPlayer
  should use them for the Media3 window. In shuffle there is no meaningful index.
- Guards: never `sync` an empty or partial list; unavailable songs stay in the deck; key by path now, by fingerprint after the migration.
- Tests to run on the phone: shuffle plays every song once before any repeat; kill the app mid-shuffle (swipe away) and the deck continues
  without repeats; Next/Previous walk history in shuffle; repeat all/one; switching shuffle on/off mid-song keeps the current song and
  does not skip; notification Next/Previous still right; screen-off background with the UI closed keeps the queue filled.

## 12. Open questions

- Developer accounts (personal vs organisation) and the Play 12-tester rule (PRD Q-02): not needed yet.
- Mac access for iOS later (not available now).
- Keep plugin sources compiled into the Android core or exclude them (LYRIC_PLUGINS) before release.
- Hide-short-audio default length and where it lives (Settings).
- Whether to keep path-keyed decks until the migration or do the migration first (proposal: controller first, migration right after).

## 13. Files to attach in the new chat

- This handoff (pasted as text).
- `mobile-snapshot.zip` from `git archive --format=zip -o mobile-snapshot.zip HEAD mobile` (repo root), so Claude reads the real mobile code.
- A screenshot of `git log --oneline -12` and `git status --short -uall`.
- The desktop files the controller slice needs (Claude cannot see this chat's attachments): from `include\Lyric\core\`:
  `ContextDeck.hpp`, `QueueFeeder.hpp`, `PlayHistory.hpp`, `AudioEngine.hpp`, `LibraryDatabase.hpp`, `SqliteTransaction.hpp` (new: lets Claude
  test with the real transaction helper); from `src\core\`: `ContextDeck.cpp`, `QueueFeeder.cpp`, `PlayHistory.cpp`, `AudioEngine.cpp`,
  `LibraryDatabase.cpp`; from `src\ui\`: `PlayerController.hpp`, `PlayerController.cpp` (the notes in section 11 summarise them; attach if exact code is needed).
- The six spec PDFs only if Claude must re-read them; the key decisions are summarised above.
