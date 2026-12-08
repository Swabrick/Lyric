#pragma once

#include "Lyric/core/ContextDeck.hpp"

#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace lyric::core {

enum class RepeatMode { Off, All, One };

/// Decides WHICH tracks the player queues next. The engine only plays what it
/// is given; the feeder keeps it supplied a few tracks ahead of what is
/// audible, from one "play context" (an album, a playlist, the whole library):
///
///  * in order: walks the context's list;
///  * shuffled: draws from the context's persistent ContextDeck, so nothing
///    repeats until everything has been heard - across restarts too;
///  * repeat Off / All (wrap, or start a new deck cycle) / One (the current
///    track again);
///  * autoplay: when a context runs out, carries on with a shuffled deck of
///    the library, supplied by a callback.
///
/// Pure logic (no audio, no Qt): PlayerController asks take() how to top the
/// queue up, which makes every rule here unit-testable.
class QueueFeeder {
public:
    using LibraryProvider = std::function<std::vector<std::string>()>;

    explicit QueueFeeder(ContextDeck& deck) : deck_(deck) {}

    /// Starts a new context. `startIndex` is the track the user chose
    /// (-1 = none, the feeder chooses: the first track, or a draw when
    /// shuffled). Call firstTrack() next to learn what to play now.
    void setContext(std::string key, std::vector<std::string> paths, int startIndex, bool shuffle);
    void clearContext();
    bool hasContext() const { return !key_.empty(); }

    /// Contexts whose key starts with "online:" hold streamed songs only: they are never shuffled
    /// into the heard-history database, never fall back to the local library when they run out, and
    /// can be extended while they play (appendPaths) with more online songs.
    static bool isOnlineKey(const std::string& key) { return key.rfind("online:", 0) == 0; }
    bool contextIsOnline() const { return hasContext() && isOnlineKey(key_); }
    /// Adds songs to the end of the running in-order context (online radio).
    void appendPaths(const std::vector<std::string>& more);
    /// The last song of the running context ("" if none).
    std::string lastPathOfContext() const { return paths_.empty() ? std::string() : paths_.back(); }
    const std::string& contextKey() const { return key_; }

    /// The track to play right now for the context just set; advances the
    /// feeder past it (and counts it as heard in the deck when shuffled).
    std::optional<std::string> firstTrack();

    bool shuffle() const { return shuffle_; }
    RepeatMode repeat() const { return repeat_; }
    void setRepeat(RepeatMode mode) { repeat_ = mode; }

    /// `provider` supplies the library's paths for autoplay; null disables it.
    void setAutoplay(bool enabled, LibraryProvider provider);
    bool autoplay() const { return autoplay_; }
    /// True once a finished context handed over to the library deck.
    bool autoplayActive() const { return autoplayActive_; }

    /// Switches shuffle on or off for the running context. `current` is the
    /// audible track: when turning shuffle on it counts as heard, when turning
    /// it off the in-order walk continues after it. The caller should clear
    /// the engine's waiting queue and top it up again.
    void setShuffle(bool on, const std::string& current);

    /// How many tracks to keep queued: `normal`, except one when repeating one.
    std::size_t lookahead(std::size_t normal) const { return repeat_ == RepeatMode::One ? 1 : normal; }

    /// Up to `wanted` tracks to append to the engine's queue now.
    std::vector<std::string> take(std::size_t wanted, const std::string& current);

    /// The membership of context `key` changed (a rescan found new songs, a
    /// playlist was edited). In a shuffled context new songs are inserted into
    /// random unplayed slots of the deck and removed ones dropped; the heard
    /// history is untouched. Returns false if `key` is not the running context.
    bool refreshMembers(const std::string& key, std::vector<std::string> paths);

    /// A track became audible: in a shuffled context it now counts as heard.
    void trackStarted(const std::string& path);

    /// A queued track was removed by the user: it counts as handled.
    void dropped(const std::string& path);

    /// Tracks drawn for the queue but not heard go back to the front of the
    /// deck (call before throwing the engine's queue away).
    void discardPending();

    /// In-order contexts only (no effect while shuffled): after the engine's waiting queue was thrown
    /// away, continue the walk right after `anchor` (the audible track, or the last track that stays
    /// queued ahead of the speakers). Without this the songs that had been handed out but never heard are
    /// lost: the cursor stays where it was and they are skipped. An unknown anchor changes nothing.
    void rewindInOrder(const std::string& anchor);

    /// "Reset play history" for the current context.
    void resetHistory();

    /// In-order tracks still to come (0 while shuffled).
    std::size_t remainingInOrder() const;

private:
    std::optional<std::string> nextTrack();
    std::optional<std::string> nextFromAutoplay();

    ContextDeck& deck_;
    std::string key_;
    std::vector<std::string> paths_;
    std::size_t cursor_ = 0;
    int startIndex_ = -1;
    bool shuffle_ = false;
    RepeatMode repeat_ = RepeatMode::Off;
    bool autoplay_ = false;
    bool autoplayActive_ = false;
    std::string lastStarted_;  ///< the track most recently handed out or heard: stands in for "current" before the player knows it
    LibraryProvider library_;
};

} // namespace lyric::core
