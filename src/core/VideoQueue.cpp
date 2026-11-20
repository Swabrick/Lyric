#include "Lyric/core/VideoQueue.hpp"

#include <algorithm>

namespace lyric::core {

bool VideoQueue::contains(const std::string& key) const {
    return std::any_of(entries_.begin(), entries_.end(), [&](const VideoQueueEntry& e) { return e.key == key; });
}

bool VideoQueue::addToEnd(VideoQueueEntry entry) {
    if (entry.key.empty() || contains(entry.key) || entries_.size() >= kMaxEntries) {
        return false;
    }
    entries_.push_back(std::move(entry));
    return true;
}

void VideoQueue::addNext(VideoQueueEntry entry) {
    if (entry.key.empty()) {
        return;
    }
    std::erase_if(entries_, [&](const VideoQueueEntry& e) { return e.key == entry.key; });
    entries_.push_front(std::move(entry));
    while (entries_.size() > kMaxEntries) {
        entries_.pop_back();
    }
}

bool VideoQueue::remove(std::size_t index) {
    if (index >= entries_.size()) {
        return false;
    }
    entries_.erase(entries_.begin() + static_cast<std::ptrdiff_t>(index));
    return true;
}

bool VideoQueue::move(std::size_t from, std::size_t to) {
    if (from >= entries_.size()) {
        return false;
    }
    to = std::min(to, entries_.size() - 1);
    if (from == to) {
        return true;
    }
    VideoQueueEntry e = std::move(entries_[from]);
    entries_.erase(entries_.begin() + static_cast<std::ptrdiff_t>(from));
    entries_.insert(entries_.begin() + static_cast<std::ptrdiff_t>(to), std::move(e));
    return true;
}

std::optional<VideoQueueEntry> VideoQueue::takeNext() {
    if (entries_.empty()) {
        return std::nullopt;
    }
    VideoQueueEntry e = std::move(entries_.front());
    entries_.pop_front();
    return e;
}

std::optional<VideoQueueEntry> VideoQueue::takeAt(std::size_t index) {
    if (index >= entries_.size()) {
        return std::nullopt;
    }
    entries_.erase(entries_.begin(), entries_.begin() + static_cast<std::ptrdiff_t>(index));
    return takeNext();
}

void VideoQueue::markPlayed(const std::string& key) {
    if (key.empty() || !played_.insert(key).second) {
        return;
    }
    playedOrder_.push_back(key);
    while (playedOrder_.size() > kMaxPlayed) {
        played_.erase(playedOrder_.front());
        playedOrder_.pop_front();
    }
}

std::vector<VideoQueueEntry> VideoQueue::suggestions(const std::vector<VideoQueueEntry>& candidates, const std::string& currentKey,
                                                     std::size_t max) const {
    std::vector<VideoQueueEntry> out;
    for (const VideoQueueEntry& c : candidates) {
        if (out.size() >= max) {
            break;
        }
        if (c.key.empty() || c.key == currentKey || contains(c.key) || wasPlayed(c.key)) {
            continue;
        }
        if (std::any_of(out.begin(), out.end(), [&](const VideoQueueEntry& e) { return e.key == c.key; })) {
            continue;
        }
        out.push_back(c);
    }
    return out;
}

}  // namespace lyric::core
