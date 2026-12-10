# Lyric mobile: handoff for chat 5

Written at the end of chat 4 (2026-12). Read this whole file first, then `mobile/UI_BACKLOG.md`. It replaces the chat 3
handoff and folds in `mobile/HANDOFF_chat4.md` (which can be deleted).

## 0. The phase we are in: UI FIXES, NOTHING IS IMPLEMENTED UNTIL BRIGHTON SAYS "GO"

Brighton is presenting his UI fixes **one at a time**. Rules for Claude in this phase:

1. When he sends a fix: record it (in the Task queue below, in `mobile/UI_BACKLOG.md`, and in project memory), restate it
   in one sentence, and stop. Ask a question only if the fix cannot be understood. **Do not implement, build or package
   anything** until he says "go" (or an equivalent). He once had to say "say ok if understood": answer with a short "ok".
2. When he says go: do ALL queued tasks together as one batch (he wants big batches), verify (section 6), package one zip
   of changed files, and give the steps and on-phone checks.
3. Never forget a queued task: re-read the queue at the start of each reply while the phase lasts.

### Task queue (add new tasks below as he sends them)

**Chat 5 status: Tasks 1 to 6 below were implemented together after "go" (2026-12-10), verified in the sandbox, NOT yet run on
a phone.** Task 6 (last in the list): everything unfinished carries "Coming soon". Standing rule he gave: before building
each task, research current design practice first (RAG). What the batch did, in one place:

- Shell: `ui/screens/shell_screen.dart` has one floating dock (mini player island resting on a ~90 percent transparent tab
  bar, no top line). Tabs: Home, Discover, Library, Downloads. Pages scroll behind the dock (`kShellInset` is 150).
- Home and Discover are ONLINE-ONLY feeds modelled on YouTube Music (`core/online_model.dart`, `ui/online_shelves.dart`).
  There is no online source, so every shelf is a skeleton labelled Coming soon. Local music is not on Home any more.
- Library: Playlists (Liked songs pinned first, pinned playlists, then the rest, "New playlist" last: `playlistRowOrder` in
  `core/ui_prefs.dart`), Albums, Artists, Songs (only Lyric's own folder: `core/lyric_scope.dart`, folder
  `<filesDir>/Lyric`), Podcasts and Audiobooks (Coming soon).
- Downloads (`ui/screens/downloads_screen.dart`): Manager (storage, Wi-Fi only switch that is saved but unused, queue and
  pause Coming soon), Albums/Artists/Songs of the phone's music, Folders (Coming soon). Phone music only appears after the
  opt-in in Settings > Library > "Add music from this phone" (`ui/screens/add_music_screen.dart`); a phone that already had
  songs counts as opted in. The startup scan in `app/lyric_app.dart` now runs only when opted in.
- Mini player: swipe left/right (`SwipeSkip` in `ui/extras.dart`), no Next button. Notification and lock screen keep their
  buttons (unchanged Kotlin).
- Now Playing rewritten (`ui/screens/now_playing_screen.dart`): cover-colour backdrop (`AmbientBackground`, colours from
  `core/art_palette.dart`; brown or orange covers are tinted blue on purpose), big cover, one lyric line (tap opens the
  lyrics page with a rise-and-fade route, `openLyrics` in `ui/nav.dart`), marquee title, thin seek bar, smaller transport
  with a clock (sleep timer) where Repeat was, Up next card (one song visible, drawer stops at the cover's lower edge).
  Repeat moved into the Up next header so the feature is not lost; Sound controls are in Settings only.
- Settings: nine groups (Library, Sound, Playback, Online and offline, Privacy and learning, Appearance, Notifications and
  lock screen, Account and sync, About and support) plus a profile name. Welcome screen on first launch only.
- Also new: full-screen Search (`ui/screens/search_screen.dart`, from the old Discover search), Activity sheet and bell,
  Song info sheet, Coming soon rows in the song menu (Karaoke, Connect, Share), lyrics display-mode chips (Coming soon),
  skeleton boxes, `UiPrefs` (`ui_prefs.json`), brown removed everywhere (placeholders, tiles, warning colour).
- Checks: Flutter analysis 0 errors and 0 warnings; 147 Dart logic checks (32 new) pass three times; no C++ or Kotlin was
  touched, so the C++ suite was not re-run.
- Known gaps (honest list): the online feeds have no content; queue reorder by drag; launch screen polish; Library sort and
  layout; Folders view; Connect, Karaoke, Mixes, podcasts, audiobooks, accounts, widgets, car (all Coming soon).

- **Task 1. Build the ENTIRE UI to completion.** Every screen and control of the design brief (App Flow doc 1 and UI/UX
  brief doc 2: screens S-01 to S-48) must exist. Anything not built yet (features that are P2/P3, need a backend or a
  licence, or are not built in the engine) must still be present in the UI and show a clear **"Coming soon"** message
  when tapped (a toast or small sheet in the app's style), instead of being missing or doing nothing. "Coming soon" is
  for things not built; do not use it to skip something that can be built now. See the coverage table in section 5.
- (next tasks: Brighton will add them in chat 5)

### Standing quality requirements (always apply)

- **Visual quality is a priority:** cover art and everything drawn on screen must be very, very high quality ("build the
  look"). Already done: art resolution chosen from size and screen density (256/512/1024 px), JPEG 94, black bars of
  video-frame pictures trimmed, high filter quality. Still open: artist pictures, sharper placeholders, a full pass on
  spacing, motion and typography against the brief. The brief's illustrations are a guide, not the ceiling.
- He is a perfectionist about details (a title must change with the sound; no dead controls).

## 1. How to work with Brighton (his stated preferences)

- Claude is the engineer; Brighton is "the hands" who runs commands. **Every terminal command in its own copy-paste code
  block.** Instructions must be complete: never skip a step he might not know. Confirm versions, paths and environment
  instead of assuming.
- He wants **large batches** so he can use the app on his own phone as soon as possible. He gives test results in batches
  and sometimes late: keep building meanwhile unless he says otherwise.
- He uploads the project as zips so Claude does not ask for files one by one. Handoff files only when he asks.
- When something is wrong in the desktop code, fix it with proof (a test).
- The time estimates in the six spec documents do not apply to him.

## 2. Project and machines

- Product: **Lyric mobile** (Android first; iOS later), a local-first music player built on the desktop app's C++ core
  (shared engine) with a Flutter UI. Specs: six PDFs (App Flow, UI/UX Brief, PRD, TRD, Backend Schema, Implementation
  Plan), Draft v1.1, 25 Nov 2026. Brighton uploads them in each chat; they are the source of truth for the UI.
- Repo: `C:\Users\Booker\Documents\Projects\Lyric` (Windows 11, PowerShell; desktop tests in MSYS2 CLANG64). Branch
  `mobile/main` (pushed to `origin/mobile/main`). Desktop code is shared: `src/core`, `include/Lyric/core`, `tests/core`.
- Native toolchain outside the repo: `C:\dev\lyric-native` (FFmpeg minimal decode-only static libs, SQLite amalgamation).
  NDK 28.2.13676358, Flutter 3.50.1 at `C:\dev\flutter`, Android SDK in `%LOCALAPPDATA%\Android\Sdk`.
- Test phone: Infinix Hot 30i X669, Android 12 (API 31), 4 GB RAM, adb id `0989025347007034`. Library of about 1,294
  songs (many YouTube-style filenames; some short junk files). Many embedded covers are video frames.
- App id `com.booker.lyric`. Dart SDK 3.14, `material_ui` is in pubspec but the code imports
  `package:flutter/material.dart` (deprecated note only).

### Daily commands (each is its own block when given to Brighton)

After unzipping a batch (**also touch `CMakeLists.txt` and `src/core/LibraryDatabase.cpp`**; Expand-Archive keeps old
times and ninja otherwise says "no work to do" or never re-reads the file list):

```powershell
cd C:\Users\Booker\Documents\Projects\Lyric
Expand-Archive -Path "$env:USERPROFILE\Downloads\<zip name>.zip" -DestinationPath . -Force
Get-ChildItem mobile\core\src\*.cpp, mobile\core\src\*.hpp, mobile\core\include\*.h, src\core\LibraryDatabase.cpp, mobile\core\CMakeLists.txt | ForEach-Object { $_.LastWriteTime = Get-Date }
powershell -ExecutionPolicy Bypass -File mobile\tools\sync_engine.ps1
```
```powershell
cd mobile\app
flutter run --profile -d 0989025347007034
```
Desktop suite (MSYS2 CLANG64): `cmake --build --preset windows-clang64-debug` then
`ctest --preset windows-clang64-debug --timeout 60 -j4`. Known load-flaky under `-j4`: `AudioEngineTest.
ThreeTracksAreCrossfadedWithTheRightTotalLengthAtEveryTransition`, `AudioEngineTransportTest.Snapshot...`,
`InputStreamTest.FileStreamBehavesLikeTheMemoryStream`: re-run them alone before suspecting code.
Check the engine exports: `llvm-nm.exe -D ...\jniLibs\arm64-v8a\liblyric_engine.so | Select-String "<function>"`.

## 3. Architecture (what exists)

**Core (C++23, shared with desktop)** `mobile/core/src` + shared `src/core`
- `queue_controller.*`: what plays next. Owns ContextDeck (persistent shuffle), QueueFeeder, PlayHistory; worker thread
  keeps 16 songs queued (0.5 s playing, 0.1 s when the queue is nearly empty, 1.5 s idle). Next/Previous (3 s rule; a
  second Previous while a jump settles is absorbed), shuffle on/off (never skips the audible song), repeat, play next,
  add to queue, remove, jump, sleep timer (fade over the last 20 s then pause; lives in the service so it survives
  closing the app), play recording callback, `seekWhenAudible` after a restore.
- `library_rpc.*`: the library as JSON (`lyric_lib_call`): counts, songs (title/default/recent, paged), song_index
  (letters), albums, artists, playlists, liked, home shelves, search, recent searches, playlist create/rename/delete/add/
  remove/reorder/membership, likes, taste_exclude/include/list, clear_history. `sortTracksByTitle` is shared with play
  contexts so Next follows the Songs list. Shelves leave out unavailable songs; suggestions leave out excluded ones.
- `library_sync.*`: the scan rules (new/changed/unchanged; **a file recognised by content fingerprint under a new path is
  a MOVE: the row keeps id, likes, plays, playlist places**; songs not listed become unavailable, never deleted; an empty
  listing changes nothing). `library_scan.*` supplies the real tag reader and fingerprint.
- `sound_rpc.*` (EQ 10 bands +-12 dB, loudness off/balanced/strong/night, crossfeed 0-3, crossfade 0-12 s, mono),
  `backup.*` (one checksummed `.lyricbackup` file: library + sound settings, never audio; restore replaces the library in
  place after saving the current one), `json_min.hpp` (strict small JSON reader/quoter).
- `lyric_c.cpp` / `lyric_c.h`: the C interface (transport, lib_call, play_context, queue_call, sound_call, sleep_call,
  lyrics_json, backup_call, resume_saved, set/get shuffle/repeat/private session...). `lyric_jni.cpp`: JNI for Kotlin.
- Desktop-shared `LibraryDatabase` is now **schema v2** (user_version): v1 `fingerprint`+`available` (old DBs are copied
  to `library.db.before-v1` then upgraded in one transaction), v2 `taste_exclusions`. Also `reorderPlaylist`,
  `backupTo`/`restoreFrom`, `markAvailability`, `movePath`. Desktop `QueueFeeder::rewindInOrder` fixes songs being lost
  when repeat changes in an in-order list (desktop `PlayerController::setRepeat` still needs to call it: **open item**).

**Android (Kotlin)** `mobile/app/android/app/src/main/kotlin/com/booker/lyric`
- `PlaybackService` (Media3 session service, engine inside it), `LyricPlayer` (SimpleBasePlayer adapter; shows the
  remembered song paused when the engine is idle and starts it on play = **cold resume**, via `lyric_resume_saved`),
  `EngineHolder` (`prepare(filesDir)` opens library and queue memory so the service works with no screen),
  `NativeEngine` (JNI), `AudioFocusController`, `ArtProvider` (cover cache, folder `art2`), `MainActivity` (channel
  `com.booker.lyric/playback`: `engine`, `art`, `backupDir`, device library scan). Manifest has `MediaButtonReceiver`.

**Flutter** `mobile/app/lib`
- `core/` pure Dart (no Flutter imports, analyzable and testable with the Dart SDK alone): models, engine_api
  (interface), library_api, player_model (polling 120/400/1000 ms, none in background; remember/resume in
  `playback.json`; serialized saves), sound_model (`sound.json`), lyrics_model, taste_model, backup_model.
- `app/`: services (AppServices + ServicesScope above MaterialApp), scanner, art_cache, lyric_app (root + splash).
- `ui/`: theme (tokens of the brief), widgets (ArtImage with automatic resolution, TrackTile, CoverCard, Segment,
  PillButton, EmptyState, showToast with `persist:false`, LibraryReloading mixin, EntityRow), sheets (song menu with
  Play next/Add to queue/Add to playlist/Like/Not interested/Snooze/Leave artist out/Go to album/artist/Remove from
  playlist, add-to-playlist, name dialog), queue_panel (the queue DRAWER), mini_player, sound_sheet, sleep_sheet,
  screens: shell (4 tabs: Home, Discover, Library, Liked), home, discover, library (Playlists/Albums/Artists/Songs with
  letter strip), collection (album/artist/playlist/liked; Play/Shuffle act in place when that list is playing; playlist
  edit mode with drag reorder), now_playing (drawer queue, tools row: Lyrics/Sound/Sleep/Queue), lyrics, settings,
  taste, backup, music_access.
- `dev/spike_screen.dart`: the first engine test screens (Settings > Developer).
- `tool/core_checks.dart`: 115 Dart logic checks (`dart run tool/core_checks.dart`).

## 4. Built-in behaviours Brighton has seen and approved on the phone

Gapless background playback, notification/lock screen with working Next/Previous, interruptions, library scan, persistent
shuffle that survives a kill, queue edits, tabs/home/discover/library/collections/likes/playlists, lyrics, sound sheet,
sleep timer, queue drawer, shuffle/play buttons acting in place, toasts that dismiss. **Batch 4 (move detection,
availability, playlist edit, letter strip) and batch 5 (cold resume, taste controls, backup/restore) were delivered but
NOT yet reported back**: treat them as untested on the phone. The riskiest is cold resume (Kotlin, never compiled in the
sandbox).

## 5. Task 1 starting inventory (written at the end of chat 4; the chat 5 batch changed most rows, see section 0)

Legend: BUILT, PARTIAL (works but differs from the brief), MISSING (build it, or "Coming soon" if it cannot be built now).

| Screen (S-xx) | Status | Notes |
|---|---|---|
| S-01 Welcome | MISSING | Home shows the access panel; no first-launch Welcome |
| S-02 Home | PARTIAL | shelves and shuffle-all card; no Pulse/hero swipe, no Mixes/Fresh Finds |
| S-03 Discover | PARTIAL | it is the search page; no genres / new-in-library shelves |
| S-04 Mini player | BUILT | no swipe gestures yet |
| S-05 Now Playing | BUILT | queue drawer; art swipe, shared-element transition missing |
| S-06 Lyrics | BUILT | display modes S-37 missing (P2) |
| S-07 Queue | BUILT (drawer) | reorder by drag missing |
| S-08 Search | BUILT inside Discover | full-screen layer variant missing |
| S-09 Sound | BUILT | output route row, speaker protection, advanced/diagnostics missing; parametric EQ S-42 and spatial S-43 are P2 |
| S-10 Collection detail | BUILT | |
| S-11 Liked | BUILT | |
| S-12 Track menu | PARTIAL | share, song info (S-28), tag fix missing |
| S-13 Library | PARTIAL | no Folders segment, no sort/list-grid options |
| S-14 Add music | PARTIAL | permission + scan panel only; folder grant / import flows (FR-LB-01/02) missing |
| S-15 Scan progress | PARTIAL | panel only; no chip/Activity |
| S-16 Settings (9 groups) | PARTIAL | flat list, not the nine groups |
| S-17 Permission rationale | PARTIAL | text inside the panel, no modal |
| S-18 Offline | n/a for local-only | gated with online content |
| S-19 Empty library | PARTIAL | |
| S-20 Lock screen / notification | BUILT | |
| S-21 Activity (bell) | MISSING | |
| S-22 Profile edit | MISSING | |
| S-23 Add to playlist | BUILT | |
| S-24 Sleep timer | BUILT | |
| S-25 Account and sync | MISSING | P2, needs backend: Coming soon |
| S-26 Video / Series | MISSING | P3: Coming soon |
| S-27 Offline downloads | MISSING | gated: Coming soon |
| S-28 Song info | MISSING | P2 |
| S-29 Motion Cover hero / S-45 idle player | MISSING | P2 |
| S-30 / S-31 Mixes, Fresh Finds, Mix detail | MISSING | P2 |
| S-32 Albums-first library | PARTIAL | Albums is the default segment; no Liked Songs album / On this device collection |
| S-33 / S-34 Download Manager / offline library | MISSING | P2 / gated |
| S-35 / S-36 / S-48 Podcasts, Audiobooks | MISSING | P2 |
| S-37 Lyrics display modes | MISSING | P2 |
| S-38 Karaoke | MISSING | P3 |
| S-39 Connect sheet | MISSING | P2 |
| S-40 Launch splash | PARTIAL | plain splash while the engine starts |
| S-41 Skeleton loading | MISSING | P1 |
| S-42 / S-43 Parametric EQ, Spatial audio | MISSING | P2 |
| S-44 Taste actions | BUILT (in the song menu) | |
| S-46 Backup and restore | BUILT | no schedule / encryption / share button |
| S-47 Playlist folder | MISSING | P2 |

Not in the brief but built: playlist edit mode, letter strip, private session, "Left out of suggestions".

## 6. How Claude verifies without a phone (do this before every delivery)

The sandbox has no Flutter and no pub.dev. `mobile/docs/sandbox_setup.sh` rebuilds a toolkit in about 5 minutes
(SQLite + GoogleTest, Dart SDK, the real Flutter framework sources from GitHub with small stand-ins for `listen` and
`ffi`), and `mobile/docs/run_checks.sh` runs everything:

```bash
bash mobile/docs/sandbox_setup.sh
REPO=/path/to/unzipped/repo bash mobile/docs/run_checks.sh
```
Expected at the end of chat 4: 176 C++ tests pass; ThreadSanitizer clean on 114 mobile tests; desktop LibraryTest has
exactly one failure that also fails on the original code (needs the real tag reader); the C layer compiles; 115 Dart
checks pass (three runs in a row); Flutter analysis shows 0 errors and 0 warnings (the "26 issues" are the
`material.dart` deprecation note). This caught real bugs in chat 4 (a crash on first load of sound settings, a save
race, a repeat bug in the shared feeder). **Kotlin and the manifest cannot be compiled here**: read them twice, keep
changes small, and tell Brighton to paste the first error lines if the Gradle build fails.
New logic goes in pure Dart under `core/` or in C++ with a test, and widgets stay thin.

## 7. Open items besides the UI queue

1. Brighton has not yet reported batch 4 and 5 on-phone results (see section 4).
2. Desktop `PlayerController::setRepeat` should call `QueueFeeder::rewindInOrder` after `discardPending()`.
3. Lyrics `.lrc` sidecars may be unreadable on Android 11+ (scoped storage); tags always work. Needs a folder grant.
4. Library queries run on the UI isolate (fine at 1,300 songs; move to a worker isolate before 50,000).
5. Shuffle deck is keyed by path (the row follows moves, the deck does not); uuid for sync (P2); backup encryption and
   a share/export button; art for artists; Smart transitions, widgets, Android Auto, iOS shell (P2 and later).
6. Governance: Brighton asked for fixes in the desktop code to come with proof; commit style on `mobile/main` is
   "Mobile: ..." for mobile work and "Fix: ..." / "Core: ..." for shared desktop code.
