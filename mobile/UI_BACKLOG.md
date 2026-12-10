# Lyric mobile: UI backlog (Brighton's requests, so nothing is forgotten)

Status: open = not done, done = shipped. Add new requests at the top of "Open". Brighton will send a full UI change list;
the plan is one dedicated UI polish batch after batch 4 is tested.

## Standing requirement
- Visual quality is a priority: cover art and everything drawn on screen must be very, very high quality.
  Done: resolution by screen density (256 / 512 / 1024 px), JPEG 94, black-bar trimming for video-frame pictures,
  high filter quality. Open: artist pictures, sharper placeholders, full pass on spacing, motion and typography.

## Task queue: Tasks 1 to 6 were implemented as one batch in chat 5 (2026-12-10), after Brighton said "go"
1. Build the ENTIRE UI to completion, "Coming soon" for anything not built. DONE (coverage in `docs/HANDOFF.md` section 5).
2. Tab bar: no visible top line, about 90 percent transparent; Liked tab replaced by Downloads (Download Manager); Home and
   Discover are online-only feeds in the YouTube Music style; Library holds playlists plus Lyric's own folder only; music
   from the phone is added only through Settings and shown in Downloads. DONE (online feeds are skeletons: no source yet).
3. Mini player rests on the tab bar edge, transparent outside the island, no Next button, swipe left/right to change song.
   DONE.
4. Now Playing redesign (cover-colour page, big cover, one lyric line, grouped title/seek/transport, clock timer, Up next
   card with drawer that stops at the cover's lower edge, swipe to change song, marquee title). DONE.
5. Library: blue/green instead of brown, "New playlist" always last, Liked songs pinned by default (unpinnable), playlists
   pinnable, no brown anywhere. DONE.
6. Everything unfinished is labelled "Coming soon". DONE.
Standing rule from Brighton: before implementing each task, research current design practice (done for this batch).
(Brighton adds the next tasks in chat 6.)

## Open
- Test the whole batch on the phone (nothing in it has run on a device yet) and report what looks or feels wrong.
- Online source behind Home, Discover and Downloads (decision D-01 is parked until the app is complete).
- Queue reorder by drag (S-07), launch screen polish (S-40), Folders view in Downloads, Library sort and layout.
- Artist pictures (a collage or the most played album's cover) instead of the placeholder circle.
- Animated transitions from the mini player to Now Playing (shared cover element), per the design brief.
- The launch screen from the brief (FR-UX-03). Skeletons are done on the online pages.
- Light touches: haptics on the letter strip and on seek; pull-to-refresh feel on Home.
- Reduce Motion and large text pass on every screen (FR-AX-04, FR-AX-02).

## Done
- Taste controls in the song menu (Not interested, Snooze, Leave artist out), Settings: Private session, Left out of suggestions, Forget what Lyric learned, Backup and restore.
- Undo toasts disappear on their own (4 s).
- Queue is a drawer pulled up by swiping, not an arrow.
- Collection pages: Play becomes Pause/Resume and Shuffle toggles silently when that list is playing.
- Shuffle and repeat show a lit state with a dot.
- Unavailable songs are dimmed with "Not on this device".
- Playlist edit mode (drag to reorder, remove), letter strip on the Songs list.
