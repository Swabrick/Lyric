# ADR 0010: Discover that follows your taste, search that starts a related playlist

Status: accepted (tune 6).

## Context

Discover showed the music home page plus general videos, with Downloads and Suggestions panels on the right.
Search ran yt-dlp for every query (several seconds) and playing a result queued the whole result list.
Played songs could appear twice in the queue list.

## Decisions

1. **Listening history (`core::ListeningLog`).** Every song that starts is recorded (title, artist, genre, how much was
   heard, tempo and energy once analysed) in a plain text file. A finished song counts fully, a skipped one little,
   and everything fades by half every three weeks. Pure C++, unit tested.
2. **Taste and mood (`core::MoodClassifier`).** Tempo, energy and major/minor give a mood (Energetic, Upbeat, Intense,
   Chill, Mellow, Melancholic); the many spellings of a genre become one name. The Now Playing card shows both.
3. **Discover is planned (`core::planDiscover`).** From the history it plans the shelves: Your top mixes, Recents,
   Recommended for today, More like <artist>, Based on your recent listening, three genre shelves, Albums picked
   for you, Popular artists, Popular songs, Release radar and Discover something new. A new random seed on every
   Refresh, plus a memory of recent queries (`discover_seen.json`) and recently shown songs, make each refresh
   pick other genres, artists and wording. The planner is deterministic for a given seed and is tested for that.
4. **Search is one request.** Search and the shelves use the music service's own search endpoint (answered in
   about a second); only if it cannot be read does yt-dlp answer, through the already-running helpers
   (`YtWorkerPool::flat`) instead of a new process. Results are kept for five minutes.
5. **Choosing a song starts a related playlist.** An online song plays and the service's song radio follows; a
   local song chosen from search plays with songs picked by `core::pickSimilar` (artist, genre, tempo within 5 %
   and half/double time, energy, key, year; at most three per artist). The result list is not queued.
6. **No duplicates.** The feeder ignores a song already in its list, lists passed to `playList` are de-duplicated,
   the radio skips songs already heard, and the history never records the same song twice in a row.
7. **Layout.** Discover has no side panels; Downloads is its own page after Library in the sidebar; no visible text
   says "YouTube".

## Not done yet

- Tempo/beat *matching* (changing a song's speed to lock beats during a transition): transitions still align
  beats and pick fade lengths, they do not time-stretch.
- Autoplay and "play next" for local songs still use the library shuffle, not the similarity ranker.
- Genres of local files come from tags only; online songs learn a genre from the shelf they were found in.
