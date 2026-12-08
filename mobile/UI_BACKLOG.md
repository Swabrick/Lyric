# Lyric mobile: UI backlog (Brighton's requests, so nothing is forgotten)

Status: open = not done, done = shipped. Add new requests at the top of "Open". Brighton will send a full UI change list;
the plan is one dedicated UI polish batch after batch 4 is tested.

## Standing requirement
- Visual quality is a priority: cover art and everything drawn on screen must be very, very high quality.
  Done: resolution by screen density (256 / 512 / 1024 px), JPEG 94, black-bar trimming for video-frame pictures,
  high filter quality. Open: artist pictures, sharper placeholders, full pass on spacing, motion and typography.

## Task queue (Brighton's tasks, in the order he gave them; nothing is implemented until he says "go")
1. **Build the ENTIRE UI to completion** (all screens and controls of the design brief, S-01 to S-48). Anything not built
   yet must show "Coming soon" when tapped. Coverage table: `mobile/docs/HANDOFF.md`, section 5.
2. (more to come: Brighton adds them one by one in chat 5)

## Open
- (waiting for Brighton's list)
- Artist pictures (a collage or the most played album's cover) instead of the placeholder circle.
- Animated transitions from the mini player to Now Playing (shared cover element), per the design brief.
- Skeleton loaders and the launch screen from the brief (FR-UX-02, FR-UX-03).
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
