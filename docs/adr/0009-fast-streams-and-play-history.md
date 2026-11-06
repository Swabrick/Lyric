# ADR 0009: Fast stream starts, a play history that stays visible, sectioned Settings

Status: accepted (tune 5). Replaces the "starting a song fast" bullet of ADR 0008.

## Context

Measured on the developer's machine (Windows, yt-dlp from pip): looking a song up took 8.6 to 11.4 s,
connecting 1.3 to 1.6 s. Every look-up started yt-dlp from scratch (Python start, import of all yt-dlp
extractors, YouTube's player script fetched and read again). The "quick" first attempt
(`player_client=android_vr`) was reported as `(normal)` on every line, which means it failed every time
and only added a wasted try. The queue list showed only the playing song and what was waiting, so a song
disappeared from the list the moment it had played, and "previous" could not be seen or chosen.

## Decisions

1. **Helpers that stay open (`YtWorkerPool`).** Two small Python programs run yt-dlp as a library and answer
   one JSON line per request. yt-dlp is imported once and keeps what it learned of the player between songs.
   If no Python with `yt_dlp` is found (a stand-alone `yt-dlp.exe` has no Python), or a helper misbehaves,
   the look-up falls back to running yt-dlp as before. The quick attempt is now off by default.
2. **Saved stream addresses (`stream_links.json`).** A googlevideo address says when it stops working
   (`expire=`) and how big the file is (`clen=`); `streamlink::stillUsable` reads both (pure functions,
   unit tested). Addresses survive restarts; a stale one is dropped and asked again once, inside `open()`.
3. **Getting songs ready (`YtResolver::warm`).** Look up + connect + keep the first piece in memory, for the
   next songs in the queue, the first songs of the Discover feed, and any card the pointer rests on for
   220 ms (`YouTubeController::hint`). Playing a prepared song needs no network for its first seconds.
4. **Read-ahead in `HttpInputStream`.** Every piece is fetched by a helper thread into memory; at half way
   through a piece the next one is requested, so a new connection never happens while the song is playing.
   A seek starts a small piece. Reads stop exactly at the end of the range (asking for more makes FFmpeg
   "reconnect" and wait several seconds).
5. **Play history (`core::PlayHistory`).** Songs that have played stay in the list above the playing one
   (dimmed); clicking one plays it again, followed by everything that played after it. Songs jumped over in
   an ordered list count as played. In shuffle, passed-over songs return to the deck as before.
6. **Settings in nine sections:** Account, Content & Visuals, Privacy, Playback, Notifications, Connections,
   Offline, Media quality, About & support. Sections without options yet say "Coming soon".
7. **New switches:** gapless playback (off leaves 0.6 s of silence when there is no crossfade), mono audio
   (average of the channels, after the DSP), device broadcast status (OS media integration sends no title,
   artist or cover when off), looping visuals, allow explicit content (E tag, skipped when off), show
   unplayable songs.

## Consequences

- The speed-up depends on a Python that has the `yt_dlp` module; Settings > Connections shows "Fast look-ups:
  Running / Not in use" with the reason, and "Test online features" times a second look-up (what the next songs cost).
- Pre-warming spends a little bandwidth (about 256 KB per prepared song, 2 MB more once it is playing).
- Explicit tags: online songs carry YouTube Music's badge; tags in local files are not read yet.
