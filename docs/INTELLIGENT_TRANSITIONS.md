# Intelligent transitions

Implements the core of `Lyric_Intelligent_Crossfade_Upgrade.md`. It only runs in **Smart** transition mode with
**Transition intelligence** set to Balanced or Strict (the application's default; the library default is Off so
the older planner and its tests are untouched).

## What runs where

    analysis (background, remembered)            planning (once per song change)          mixing (engine thread)
    ---------------------------------            --------------------------------         ----------------------
    ActivityExtractor: lead-vocal and            planIntelligentTransition:               Crossfader + EnvelopeSpec:
    percussion timelines (0.2 s hop)             candidate (start, length, entry,         equal-power family shapes,
    + tempo, key, loudness (existing)            envelope) -> vocal / rhythm conflict     optional correlation-aware gain
    -> TrackAnalysis::musical                    seconds, beat lock, keys, energy -> score
    -> analysis_cache.txt (permanent)            -> TransitionPlan (+ label, reason)

## Vocal and percussion activity (`ActivityAnalysis`)

Per 46 ms window (about 22 kHz, mid and side from ONE complex FFT): how centred the energy is in 250 to 3400 Hz,
how much of the spectrum lives in the vocal band, tonality, steadiness. Two gates the rest cannot argue with: the
sound must be in the vocal band and (in stereo) near the centre. Percussion = sudden energy rises (dB) in the whole
signal, its low band (kick) and its top (snare/hats). Everything has a confidence (little signal or an undecided
score lowers it; mono lowers it). Phrases come from hysteresis (start above 0.6, end below 0.4, merge breaths,
drop blips). "Unknown" is never treated as "silent".

**Limits:** it is a heuristic, not source separation. A centred lead synth or a centred guitar solo can look like a
vocal; a very dry, very quiet or heavily doubled vocal can be missed. The confidence values are the honest part:
Strict treats unknown as 0.7 of a vocal, Balanced as 0.4. The detector's constants (`ActivityAnalysis.cpp`) were
tuned on synthetic material only and need the listening test matrix on real music.

## Planner

Candidates: fade starts at the end, earlier, at the end of the last vocal phrase, snapped to the outgoing beat grid;
entries at the incoming start, its first beat, later bars, or timed so its first vocal arrives after most of the fade;
lengths from a 0.4 s microfade up to the length preference; envelopes Smooth, S-curve, Hold-then-release, Staged.
Conflict = seconds where BOTH songs are audible (gain 0.3 or more) and both have a lead vocal (or both a driving
rhythm). Vocal protection rejects candidates over the allowed overlap (Balanced 0.4 s, Strict 0 s) when both vocal
analyses are reliable (confidence 0.4 or more); if none remain it hands off with a 0.4 s clean handoff at the best gap.
Without a reliable vocal analysis the length is capped (2 s Balanced, 1 s Strict). The label and a one-sentence
reason are kept in `TransitionPlan` and shown in Settings, Playback and in Sound, Diagnostics.

## Fallbacks

Plan not ready or too late, with intelligence on: a **1 s** smooth equal-power handoff (`TransitionOptions::
fallbackSeconds`), never the user's long crossfade. On a real device the engine no longer waits for analysis
beyond what the queued audio covers.

## Mixer

`Crossfader::start(frames, EnvelopeSpec, correlationAware, rate)`. All equal-power-family shapes keep gain squared
sums at 1; Hold-then-release and Staged are two smoothstep segments joined with zero slope. With correlation
awareness the mix is rescaled by `1 / sqrt(1 + 2 rho g_o g_i / (g_o^2 + g_i^2))` using a smoothed running estimate of the two
songs' waveform correlation, so a transition between two copies of one thing does not swell by 3 dB. The final limiter
from the sound upgrade stays after the mix as the peak guard.

## Permanent analysis

`TrackAnalysisCache::setStoreFile` (`analysis_cache.txt`): one line per song, keyed by path + size + modification time +
`kAnalysisStoreVersion` (raise it whenever the analyser changes). Timelines are stored at 0.4 s, 4 bits (about 2 KB per
song). The key is not a content fingerprint: a file replaced by an identical-size, identical-time file would be trusted.

## Added after the first version

* **Bar and phrase structure** (`PhraseAnalysis`): the first beat of the bar from low-band onset accents (kick and bass hit
  harder on beat 1), and 4 or 8 bar phrases from how much the music changes (level, kick activity, vocal, rhythm) across each
  boundary. Stored with the analysis. The planner starts fades on phrase boundaries and enters the next song on its first bar
  or phrase. Verified on a synthetic 64 s song: all four downbeat offsets and the 16 s phrase grid are found exactly.
  Assumes 4/4 and a steady tempo; for anything else the confidences are low and the planner ignores it.
* **Bass hand-over** (`Crossfader`, `bassHandover`): below about 140 Hz the outgoing song keeps its bass for the first third
  of the overlap and the incoming bass takes over in the last third (two basslines or kicks never sum); everything above
  follows the envelope. The planner asks for it when both songs drive a rhythm through an overlap of 2.5 s or more.
* **Bounded analysis** (`AnalysisPool`): at most two worker threads (half the processor threads) analyse songs in the order
  asked for, for both the full analysis and the loudness measurement.
* **Content fingerprints** (`FileFingerprint`): size plus a hash of three 16 KB samples. A moved, renamed, copied or touched
  file is recognised from the store without decoding. (The stored record version is now 5.)

## Still open

Section labelling (intro, verse, chorus: needs repetition detection); anacrusis; tempo drift and meter other than 4/4;
battery and thermal adaptation; a per-transition manual override and the transition label on the Now Playing screen (it is
in Settings and Diagnostics); the listening-test matrix and tuning of every threshold in `ActivityAnalysis.cpp`,
`PhraseAnalysis.cpp` and `IntelligentPlanner.cpp`.
