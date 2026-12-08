# Lyric mobile: handoff after chat 4 (batches 1 to 5)

Read this first in the next chat, together with HANDOFF.md (still valid for the environment and commands).

## What exists now

**Core (C++, shared with desktop)** `mobile/core/src`
- `queue_controller.*`: what plays next. Owns ContextDeck (persistent shuffle), QueueFeeder, PlayHistory. Keeps 16 songs queued with its own worker thread (0.5 s while playing, 0.1 s when the queue is nearly empty, 1.5 s idle). Next, Previous (3 s rule, double-tap absorbed while a jump settles), shuffle on/off, repeat, play next, add to queue, remove, jump, sleep timer (fade over last 20 s, then pause; lives in the service, survives closing the app), records plays through a callback.
- `library_rpc.*`: the library as JSON: counts, songs (title / default / recent order, paged), albums, artists, playlists, liked, home shelves, search, recent searches, playlist create / rename / delete / add / remove / membership, likes. `sortTracksByTitle` is shared with `lyric_play_context` so Next follows the Songs list order.
- `sound_rpc.*`: EQ (10 bands, plus or minus 12 dB), loudness (off, balanced, strong, night), crossfeed (0 to 3), crossfade seconds, mono. A bad request changes nothing.
- `json_min.hpp`: tiny JSON reader (strict, depth limited) and quoting.
- `lyric_c.cpp`: the C interface. New this chat: lyric_play_context, lyric_lib_call, lyric_queue_call, lyric_sound_call, lyric_sleep_call, lyric_lyrics_json, lyric_shuffle_all, lyric_queue_open, set/get shuffle and repeat.

**Desktop core change** `QueueFeeder::rewindInOrder` (+ `tests/core/QueueFeederRewindTest.cpp`): fixes songs being lost when repeat changes in an in-order list. `PlayerController::setRepeat` on the desktop still needs to call it after `discardPending()` (not done).

**App (Flutter)** `mobile/app/lib`
- `core/` pure Dart (analyzable and testable without Flutter): models, engine_api (interface), library_api, player_model (polling, resume after kill, state in `playback.json`), sound_model (`sound.json`), lyrics_model (indexAt, sleep info).
- `app/`: services (AppServices, ServicesScope), scanner, art_cache, lyric_app (root).
- `ui/`: theme (tokens of the design brief), widgets, sheets, mini_player, sound_sheet, sleep_sheet, screens (shell with 4 tabs, home, discover, library, collection, now_playing, lyrics, settings, music_access).
- `dev/spike_screen.dart`: the old engine test screens (Settings, Developer).
- Android: `ArtProvider.kt` cuts one cached JPEG per album (embedded picture, else cover.jpg / folder.jpg beside the song); `MainActivity` has the `art` channel method.

## How the logic is checked without a phone (no Flutter needed)

- C++: GoogleTest in `mobile/core/tests` (queue controller with a fake engine, JSON reader and library RPC over a real in-memory LibraryDatabase, sound RPC, lyrics JSON). The desktop feeder, deck, history and library tests also run in this sandbox setup.
- Dart: `cd mobile/app && dart run tool/core_checks.dart` (models, library API, player model with resume, sound settings, lyrics, sleep). 80 checks.
- The UI was analyzed against the real Flutter framework sources (0 errors, 0 warnings; only the `material.dart` deprecation note). Widgets have never run on a device as of this note.

## Brighton's standing requirements (stated in chat 4)

- **Visual quality is a priority:** cover art and anything else drawn on screen must be very, very high quality, to build the look. Done so far: cover resolution is chosen from size and screen density (256, 512 or 1024 px, never stretched), JPEG quality 94, black bars from video-frame pictures are trimmed, high filter quality when drawn. Still to do: artist pictures, sharper placeholders, optional art from the web only if he agrees, and a full pass on spacing, motion and typography against the design brief.
- **Work in big batches** and get to a usable app on his phone quickly.

## Added in batches 4 and 5

- Library schema v2 (`LibraryDatabase`): v1 = `fingerprint`, `available`; v2 = `taste_exclusions`. Old databases are upgraded in place (copy kept as `library.db.before-v1`). `library_sync.*` is the scan logic (moved files keep their row; missing files become unavailable, never deleted; an empty listing changes nothing).
- Playlist reorder, letter strip on Songs, dimmed "Not on this device" songs.
- Cold resume: `lyric_resume_saved` + Kotlin `LyricPlayer` shows the remembered song paused and a play button restores it; `MediaButtonReceiver` in the manifest; the service prepares the engine itself (`EngineHolder.prepare`). Dart writes `resumeRequest` into `playback.json` and `request` into `sound.json` for it.
- Taste controls (exclude, snooze, not interested; private session; forget history) and backup/restore (`backup.*`, one checksummed `.lyricbackup` file in the app's external files folder `backups`).

## Known debts and next slices (in order)

1. **Test the UI on the phone** (batch 2 and 3 checks were not reported back yet).
2. (done in batch 4) Fingerprint identity. Still open: uuid for sync (P2), shuffle deck keyed by fingerprint, backup passphrase (AES) and a share/export button for backups.
3. Lyrics: sidecar `.lrc` may be unreadable on Android 11+ (scoped storage); embedded tags always work. Needs a folder grant (SAF) for sidecars.
4. (done in batch 5, needs on-device confirmation) Cold resume from the lock screen or a Bluetooth button after the app was killed.
5. Playlist reorder and edit mode, alphabet scrubber, accent-aware sort for non-ASCII titles, artist pictures, Albums-first library per PRD, taste controls, local backup and restore.
6. Library queries run synchronously on the UI isolate (fine at 1,300 songs; move to a worker isolate before 50,000).
7. Desktop: add the `rewindInOrder` call to `PlayerController::setRepeat`.
8. Smart transitions, EQ per output, widgets, Android Auto, iOS shell (P2 and later).

## Conventions that matter

- Native files are stamped with the current time after unzipping (ninja ignores older zip times).
- JSON is the interface between Dart and the core for everything except the transport functions, so new screens rarely need new C functions.
- The shuffle deck key is the context ("library", "album:artist\u001falbum", "artist:x", "playlist:id", "liked", "list").
