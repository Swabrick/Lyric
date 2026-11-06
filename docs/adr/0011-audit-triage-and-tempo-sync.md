# ADR 0011: Outside reviews checked against the code, and tempo-matched transitions

Status: accepted (tune 7).

## The two reviews

Two written reviews of the project were checked claim by claim against the source. A claim was acted on only
when it could be reproduced (a failing test first, then the fix).

Reproduced and fixed:

- **Tracks were not converted to the engine's format.** The decoder delivered each file's own sample rate and
  channel count, but the engine mixes at one rate. A 44.1 kHz song on a 48 kHz output played about 9 % too fast and
  sharp; a mono song played at double speed. `AudioDecoder::setOutputFormat` now has libswresample convert rate and
  channels, and the engine asks for its own format. (`AudioFormatNormalizationTest`)
- **A scan that could not see everything deleted records.** An unplugged drive or a read error part way made the
  scanner think the songs were gone and remove them from the library; a file that was unreadable for a moment
  lost its record. Scans now report `complete`, forget nothing unless complete, and keep the record of a file that is
  present but unreadable. (`LibraryScannerSafetyTest`)
- **Transactions committed even when a statement failed** (the shuffle deck). `SqliteTransaction` rolls back when any
  statement inside failed. (`SqliteTransactionTest`)
- Settings are no longer saved by deleting the old file first; picture downloads are written whole or not at all,
  de-duplicated while in flight and limited to about 12 s; program error output is kept to its last 16 KB; the
  helper pool's shutdown with look-ups waiting was tested; a CMake policy is only set where it exists; the MSYS2
  folder is configurable (`LYRIC_MSYS2_ROOT`); runtime files are ignored by git.

Not changed, with reasons:

- *Copying runtime DLLs fails on a conflict* (a log in the review): not reproducible on the maintainer's machine,
  where the build and every test pass; the script is left as it is.
- *Pictures should be cached by QML*: the images are served by Lyric's own 64 MB provider cache; turning on QML's
  cache could keep a "not loaded yet" placeholder for the whole session. Not changed without measurements.
- *Spectrum bars as custom scene-graph nodes*, *lock-free audio path*, *library search on a worker thread*: the
  visualizer is already a C++ item, the sound card callback only reads a ring buffer, and no measurement showed
  a problem; kept as future work with measurements first.

## Tempo-matched transitions

When two songs' tempos are within 6 % (also at half or double time), the transition planner now also gives the
incoming song a playback rate (`TransitionPlan::incomingRate`). During the fade the engine reads it through
`VariableSpeedReader` (linear interpolation) at that rate so its beats stay on the outgoing song's beats, then
eases back to its own speed over six seconds; the song's clock follows the real source position.
Pitch moves with the speed (at most about one semitone). A setting, "Match tempo", turns it off.
(`VariableSpeedReaderTest`, `TransitionPlannerTest`, `AudioEngineTempoSyncTest`)

Autoplay now continues with songs that go with the last one (`core::pickSimilar`) instead of the whole library.
