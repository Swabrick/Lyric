# ADR 0008: Online content - YouTube feed, streaming and downloads (Phase 2)

**Status:** Accepted. Built and tested against local stand-ins for YouTube; not yet confirmed against the live service.

## Context

The handout's Phase 2 asks for network sources behind `IInputStream` and a `yt-dlp` subprocess for address
resolution. The Discover screen is to feel like a YouTube home page (music-leaning), play what is on it,
and let the listener download it. Reading YouTube's player scripts, ciphers and anti-bot tokens ourselves
(as some players do) breaks whenever YouTube changes them and is a maintenance burden for one person.

## Decision

Four pieces, none of which reads YouTube's player code:

1. **Feed** (`YtFeed`, `YouTubeController`). The shelves (rows of cards) come from YouTube's feed
   endpoint: the music home ("WEB_REMIX", about 60 % of what is shown) and the general home ("WEB", about
   40 %), woven by `weaveByRatio`. The parser looks for the pieces it knows (titles, picture lists, video /
   playlist / browse ids) wherever they sit inside a shelf, and drops a card, never the page, when a piece
   is missing. If YouTube answers in a shape that yields nothing, the shelves are built from `yt-dlp` searches
   instead. The last good feed is saved and shown first, so Discover is not empty offline. "Save feed details"
   in Settings writes the raw answers, which is what is needed to fix the parser if YouTube changes.
2. **Resolving** (`YtDlp`, `YtResolver`). `yt-dlp` is run as a program (no console window); it is found
   from Settings, beside `lyric.exe`, in Lyric's tools folder (where "Install" puts it) or on PATH. A video's
   best audio stream is looked up with `-J` and remembered for 20 minutes. Lyric updates the program
   itself when asked (`-U`).
3. **Streaming** (`HttpInputStream`, scheme `yt://<video id>`). A song is an address; the decoder opens it
   through the `InputStreamRegistry`. `HttpInputStream` reads the file in pieces of 2 MB with a range request
   each (video sites throttle one huge request), seeks by starting a new piece, and retries a broken piece
   once. The transport is FFmpeg's own HTTP client, the library that decodes the audio, so TLS comes with
   the FFmpeg build (Settings shows whether it can open https). Streamed songs are not analysed (BPM, loudness):
   that would download them twice, so they use the plain crossfade. Cover pictures from the web are fetched by
   the image provider with a plain blocking download (`HttpInputStream::fetchAll`) on its own thread and cached on disk.
4. **Downloads** (`YouTubeController`). Jobs run `yt-dlp` two at a time with progress read from its output
   (`--progress-template`) and the final path from `--print after_move:filepath`. Audio: Opus, M4A, MP3,
   FLAC, WAV, OGG Vorbis, AAC, ALAC; lossy formats take a bit rate; Opus and M4A keep YouTube's own audio
   without re-encoding. Video: the tallest picture wanted (144p to 2160p) and MKV, MP4 or WebM, merged by
   ffmpeg. Files go to `Music\Lyric Downloads` (videos in its `Videos` folder), which are added to the music
   and video libraries so they appear on Home and in the Library.

## Online listening is its own world (added after first use)

- **A separate context.** Streamed songs are played as the context `online:session` (`QueueFeeder`): in
  order, never shuffled into the heard-history database, and it never falls back to the local library
  when it runs out (`nextFromAutoplay` is skipped for online contexts). The player reports
  `onlineMode`, and the mini player shows "Online".
- **Radio.** When the online list has one song left, `PlayerController` emits `onlineQueueLow(last)`;
  `YouTubeController` adds YouTube Music's radio for that song (`watch?v=<id>&list=RDAMVM<id>`,
  flat listing, songs not yet seen in this list), falling back once to a search for the same artist.
  This can be switched off in Settings ("Keep playing similar songs").
- **Starting sooner.** (1) The next two songs are looked up in the background while the current one
  plays; lookups of one video are shared (`YtResolver` in-flight table). (2) The first lookup asks yt-dlp
  for a client that needs no player-script download (`player_client=android_vr`), with the normal way as
  the fallback. (3) The first request of a stream is 256 KB (`firstChunkBytes`), and FFmpeg is told to probe
  at most 192 KB / 1 s for network streams. (4) Timings are written to the stream log shown in Settings.
- **Pictures.** A plain video's picture is always `https://i.ytimg.com/vi/<id>/hq720.jpg` (JPEG); the image
  provider falls back to `hqdefault`, `mqdefault` and `default`, rewrites `.webp` to `.jpg`, and sends
  `Accept` / `Referer` headers. "Test online features" in Settings checks https, a picture, a lookup and
  the first bytes, with timings.

## Online listening is its own context (amendment)

- A streamed list is a context whose key starts with `online:` (`QueueFeeder::isOnlineKey`). It is played
  in order, is never shuffled into the persistent history, and never falls back to the local library when
  it runs out (the "autoplay" of the library is switched off for it). The mini player says "Online".
- When the list is down to its last song, the player asks for more (`onlineQueueLow`); the controller adds
  YouTube Music's radio for that song (`watch?v=ID&list=RDAMVMID`), or a search for the same artist if the
  radio has nothing new, and `appendOnline` extends the running list. "Keep playing similar songs" in
  Settings turns this off.
- Starting a song fast: while a song plays, the next two are looked up in the background; two asks for
  the same video share one yt-dlp run; the first lookup asks for a client that needs no player script
  (`player_client=android_vr`) and falls back to the normal way; the first 256 KB piece is small; FFmpeg
  probes a network stream lightly (192 KB, 1 s). "Recent streams" in Settings shows what took how long, and
  "Test online features" times each step.
- Pictures: a plain video uses its own `hq720.jpg` (then `hqdefault`, `mqdefault`); a WebP address is
  replaced by its JPEG; the picture request sends `Accept` and `Referer` headers.

## Consequences

- YouTube's own terms restrict downloading and the extractor works against their wishes; this is a personal
  tool, and what is downloaded is the listener's responsibility.
- `yt-dlp` needs updating every few weeks; "Update" in Settings does it. ffmpeg is needed for converting,
  merging and cover art (a missing ffmpeg is reported in Settings and in the download dialog).
- The feed request names a client version; if YouTube stops accepting it the fallback searches keep Discover working.
- Tested in the sandbox with a fake server and fake `yt-dlp` (`tools/sandbox/ui/yt_check.cpp`): feed, fallback,
  search, albums, streaming playback with range requests, downloads (queue, progress, failure, retry, cancel).
