# Lyric - User manual

Lyric plays your music and videos from folders on your computer. It remembers
what you have played, keeps your place in videos and shows the music with a
live spectrum when you step away.

## Getting started

1. Open **Settings** (bottom-left) and press **Add music folder** (or `Ctrl+O`).
   Lyric scans the folder and its sub-folders; it re-checks them every time it starts.
2. Go to **Library** and press a song, an album, an artist or a playlist.
3. For shows, open **Library -> Series** and press **Add video folder**.

The left rail has **Discover** (new things to listen to: mixes, artists, albums and
suggestions; this is where online content will go), **Home** (your own media, folder by
folder, as music, movies or series) and **Library**. Under them are **Liked Songs** and
your own playlists; press **+** next to *Your Playlists* to make a new one.

**Discover** is a YouTube-style home: rows of music (about 60 %) and of general YouTube (about
40 %). Press a card to play it (it streams, nothing is saved), open an album or playlist to see its
songs, and use the **...** button (or right-click) for *Play next*, *Add to queue* and *Download...*.
The box at the top searches YouTube while you are on Discover. The first time, Settings -> Online
needs **yt-dlp** installed (one button) and, for converting and cover art, **ffmpeg**.

**Downloads** (the panel on the right of Discover): choose audio (Opus, M4A, MP3, FLAC, WAV, OGG,
AAC, ALAC, with a bit rate for the lossy ones) or video (up to the height you pick, as MKV, MP4 or
WebM). Files go to `Music\Lyric Downloads` (videos in its `Videos` folder) and then show up on
Home and in the Library by themselves.

**Online listening stays online.** What you play from Discover is its own list: it plays in order,
keeps adding songs like the last one (YouTube Music's radio) and never switches to your own library.
The mini player shows "Online" beside the artist. Settings -> Online has *Keep playing similar songs*,
*Test online features* (checks each step and how long it takes) and *Recent streams* (what was slow).

While you listen to something from Discover, the queue holds online songs only: when the list is about to
end, Lyric adds songs like the last one (Settings -> Online -> *Keep playing similar songs*), and it never
slips into your own library. The mini player says "Online". If a song is slow to start, or pictures are
missing, Settings -> Online -> *Run test* shows which part is the problem and how long each step takes. Opening Lyric offline starts on Home; online it starts
where you left off.

**Search** is the box at the top: it narrows what the screen you are on shows. On Home it
filters your folders and files, in the Library it filters the open tab (or the open album,
artist or playlist), on Discover it filters what Discover shows. The grey hint in the box
says what it will search. Changing screen clears it. `Ctrl+F` jumps to the box.

You can also drop audio or video files on the window, or open them from the
command line: `lyric song.mp3`, `lyric movie.mkv`.

## Playing music

| | |
|---|---|
| **Home** | The playing song, its lyrics (a `.lrc` file next to the song, or lyrics in its tags), tempo / key / energy, and the queue |
| **Now Playing** (click the song in the bar at the bottom) | A large view with the editable **Up Next** list |
| **Shuffle** | Plays a list in random order **without repeating a song until all of them have played** - even after you close and reopen Lyric. Each list (the whole library, a playlist, an album...) has its own memory |
| **Repeat** | Off -> all -> one (the small 1 shows repeat-one) |
| **Autoplay** | When an album or playlist ends, continue with a shuffle of your whole library |
| **Reset play history** (Settings -> Playing) | Starts the current shuffle over |

**Up Next:** hover a waiting song to move it up or down or remove it. The first
song or two are already being prepared and can't be changed. Use the `...`
menu on any song for **Play next** and **Add to queue**.

New songs found by a rescan join a running whole-library shuffle at random
places, without disturbing what has already played.

## Sound

**Settings -> Transitions**: *Simple* is a plain crossfade of the length you choose.
*Smart* analyses each song (the first one takes a moment): it matches loudness
(you pick the target, in LUFS) and, when two songs have the same tempo, starts the fade
on a beat. **Equalizer**: ten bands from 31 Hz to 16 kHz, seven presets;
double-click a slider to zero it. **Headphones**: *Crossfeed* blends a little of each
ear into the other, which is less tiring on headphones - leave it off for speakers.

Changes to the equalizer, crossfeed and plugins are heard after a few seconds
(the engine works about five seconds ahead of the speakers so playback never stutters).

## Videos and series

Opening a video (from the Series screen, by dropping a file, or from the
command line) fills the window with the picture. Move the mouse to show the
controls; they hide after three quiet seconds. Lyric pauses your music while a video plays.

| Key | Does |
|---|---|
| Space or click | Pause / play |
| Left / Right | Back / forward 5 s (with Shift: 30 s) |
| Up / Down or mouse wheel | Volume |
| F, F11 or double-click | Fullscreen |
| N / P | Next / previous (P restarts the video if it has played a while) |
| A / S | Audio track / subtitle menus |
| Z / X or [ / ] | Subtitle delay -/+ 0.1 s (also in the Subtitles menu, in 0.05 s steps) |
| Esc | Close a menu, leave fullscreen, or go back |

Lyric **resumes** every video where you left it, with the same audio track,
subtitles and delay, and forgets the position when you reach the end. **Continue
watching** (Series screen) lists unfinished videos. When an episode ends the next
one starts. The readout bottom-right shows whether the picture is decoded by your
graphics card (`GPU decode: d3d11va`) or by the CPU (`Decoding: software`).

**Series screen:** shows are grouped by season and episode from file names like
`Show.S01E05.mkv`, `Show 1x05`, or `[Group] Show - 05`. A **flagged row** means
an episode is **missing** (for example episode 4 between 3 and 5). An episode
shown with an amber badge **differs from the rest of its season** (a 720p file
among 1080p ones, a different frame rate or audio layout). Files whose names
cannot be understood are left out.

## Keys and media buttons

`Ctrl+O` add folder - `Ctrl+F` search - `Space` play/pause - `Left/Right` seek 5 s -
`Ctrl+Left/Right` previous/next - `Up/Down` volume - `Esc` leave Now Playing.

Your keyboard's media keys and a Bluetooth headset's buttons control playback
(Settings -> System media controls says which mechanism is active). On Linux,
desktop media widgets and `playerctl` work through MPRIS.

On Windows, Lyric also puts a small icon in the notification area (hover it to see
what is playing). When a new track starts while another program is in front, a
pop-up shows its title and artist; click the icon or the pop-up to bring Lyric
forward. No pop-up appears while Lyric is the window you are using.

## Idle screen

When music plays and you haven't touched the keyboard or mouse for 20 seconds
(Settings -> Idle screen: never / 10 s / 20 s / 1 min / 3 min), Lyric fades to a
dark screen with a live spectrum and drifting stars, tinted with the colours of
the album art. Any key or mouse movement brings the app back.

## Appearance and profile

**Settings -> Appearance**: *Solid*, or on Windows 11 *Mica* / *Acrylic* so the desktop shows
through the panels (shown only where your Windows supports it). **Profile**: a name and
picture for the corner of the window; they stay on this computer.

## Plugins

Plugin libraries (`.dll` on Windows, `.so` on Linux) go in the plugin folder
(**Settings -> Plugins -> Open**). Lyric lists each one, tells you why one
could not load, and lets you switch each on or off; your choices are remembered.
Audio-filter plugins process the sound after the equalizer and crossfeed.

## Where Lyric keeps things

The library, play history, settings and video positions are in your user data
folder (Qt's app-data folder, typically `%APPDATA%\Lyric` on Windows): the library
database, `shuffle.sqlite3`, `video_state.sqlite3`, `settings.ini`, `series.ini`,
`plugins.ini` and the `plugins` folder. Deleting a file resets just that part.

## Troubleshooting

- **A video is choppy or the CPU is busy:** check the readout; `Decoding: software`
  means hardware decoding is not in use for that file.
- **A plugin does not load:** the reason is shown under its name (wrong API version,
  not a Lyric plugin, missing dependency).
- **Media keys do nothing:** another program may have taken them; Settings ->
  System media controls says so.
- **Discover is empty or says it could not load YouTube:** press Refresh; if it stays empty, update yt-dlp
  (Settings -> Online) and use *Save feed details* to keep what YouTube answered.
- **A song will not stream:** Settings -> Online shows whether yt-dlp is found and whether this FFmpeg can
  open https. Some videos are blocked in your country or need a signed-in browser (choose one there).
- **No track pop-ups on Windows:** they only appear while Lyric is not in front,
  and Windows hides them in Focus Assist / Do Not Disturb. The icon may sit in the
  hidden-icons arrow of the taskbar.
- **No sound / wrong device:** Lyric uses the system's default output device.
