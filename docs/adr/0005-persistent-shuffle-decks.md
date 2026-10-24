# ADR 0005: Persistent shuffle decks per play context

**Status:** Accepted

## Context

Module 2 requires a shuffle in which no track repeats until all others have
played, **across shutdowns, crashes and reboots** ("100-Year Memory Deck"), with
new tracks inserted into random unplayed slots without disturbing the history,
and an explicit way to reset the history.

Two things pull against each other:

- `ShuffleEngine` / `ShuffleDatabase` implement the handout's design literally:
  tracks are identified by a SHA-256 of their header plus the file-system id,
  and the deck is built by scanning *folders*.
- The finished application shuffles *lists the user picks*: the whole library,
  a playlist, an album, an artist, "Liked songs". Each is a different set of
  tracks, and a track can be in several of them.

## Decision

Keep `ShuffleEngine` (still tested, and the reference for the identity scheme)
and add **`ContextDeck`** for the application: one persistent deck **per play
context**, keyed by a context name (`library`, `playlist:7`, `album:Artist|Name`,
`liked`...) and identified by **library path**.

- SQLite table `deck(context, path, state, pos)`; `state` is `unplayed`,
  `pending` or `played`; `pos` orders the deck.
- A new context is shuffled with Fisher-Yates. Drawing takes the lowest `pos`.
- **Pending state:** the player queues about six tracks ahead of what is
  audible. Those are *drawn but not heard*. They become `played` only when they
  actually start; a crash, a context change, a shuffle toggle or an edit to the
  queue returns them to the *front* of the deck in their old order. This keeps
  the invariant honest: a track counts as played only if it was played.
- New library tracks (`sync`) get a uniformly random `pos` inside the unplayed
  range; removed ones disappear from every state; `played` is never touched.
- A finished cycle reshuffles all tracks; the track heard last never opens the
  next cycle.
- `QueueFeeder` (Qt-free) turns a context into "what to queue next": in order,
  shuffled, repeat off/all/one, and autoplay into a library deck when a context
  ends. `PlayerController` is a thin shell around it.

## Consequences

- Identification by path means a renamed/moved file counts as removed + new
  (it re-enters the deck unplayed). The folder-scan engine's SHA-256 scheme
  would survive renames; using it here would need hashing every file on every
  context change (20k tracks), which is the trade-off we declined. `ContextDeck`
  could adopt the library's track ids with no change to its logic.
- A 20,000-track deck is built and drawn from well inside a second (asserted in
  `ContextDeckTest`); a draw is one indexed query.
- State survives restarts because every mutation is a committed SQLite write
  (WAL mode); a crash can lose at most the tracks that were queued but not yet heard,
  and those are restored from `pending`.

## Verification

`ContextDeckTest` (non-repeat across simulated restarts, pending rollback after a
"crash", mid-deck insertion, cycle change, 20k tracks), `QueueFeederTest`, and an
end-to-end harness run that plays 3 songs, restarts, and checks the remaining 5
play with no repeat.
