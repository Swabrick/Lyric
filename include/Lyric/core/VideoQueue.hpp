#pragma once

#include <cstddef>
#include <deque>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace lyric::core {

/// One video in the watch queue: a file path or a web address, with what is known about it for showing in a list.
struct VideoQueueEntry {
    std::string key;           ///< the path or address that is opened
    std::string title;
    std::string subtitle;      ///< channel, or show and episode
    std::string thumb;         ///< picture address (may be empty)
    double durationSeconds = 0.0;
};

/// The "Up next" list of the video player: videos the person chose to watch next, in order, ahead of whatever the
/// current playlist or the suggestions would play. Also remembers which videos were already played this session, so
/// suggestions do not offer them again. Plain data and logic; no Qt.
class VideoQueue {
public:
    static constexpr std::size_t kMaxEntries = 100;
    static constexpr std::size_t kMaxPlayed = 300;

    /// Adds to the end. A video that is already waiting in the queue is not added twice (false).
    bool addToEnd(VideoQueueEntry entry);
    /// Adds at the front: the next video to play. A video already in the queue is moved to the front.
    void addNext(VideoQueueEntry entry);

    bool remove(std::size_t index);
    /// Moves the entry at `from` so that it ends up at position `to` (both clamped to the list).
    bool move(std::size_t from, std::size_t to);
    void clear() { entries_.clear(); }

    /// Takes the first entry out of the queue (the one that plays now), if any.
    std::optional<VideoQueueEntry> takeNext();
    /// Plays the entry at `index`: it is taken out, and the ones before it are dropped (they were skipped over).
    std::optional<VideoQueueEntry> takeAt(std::size_t index);

    const std::deque<VideoQueueEntry>& entries() const { return entries_; }
    std::size_t size() const { return entries_.size(); }
    bool empty() const { return entries_.empty(); }
    bool contains(const std::string& key) const;

    void markPlayed(const std::string& key);
    bool wasPlayed(const std::string& key) const { return played_.count(key) != 0; }
    void clearPlayed() { played_.clear(); playedOrder_.clear(); }

    /// From `candidates` (in the order given), the ones that are neither queued, nor already played, nor the
    /// current video: at most `max` of them.
    std::vector<VideoQueueEntry> suggestions(const std::vector<VideoQueueEntry>& candidates, const std::string& currentKey,
                                             std::size_t max) const;

private:
    std::deque<VideoQueueEntry> entries_;
    std::set<std::string> played_;
    std::deque<std::string> playedOrder_;
};

}  // namespace lyric::core
