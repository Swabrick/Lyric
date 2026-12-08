#include "Lyric/core/QueueFeeder.hpp"

#include <algorithm>
#include <utility>

namespace lyric::core {

namespace {
constexpr const char* kAutoplayKey = "autoplay:library";
}

void QueueFeeder::setContext(std::string key, std::vector<std::string> paths, int startIndex, bool shuffle) {
    if (hasContext() && shuffle_) {
        deck_.rollbackPending(key_);  // tracks drawn for the old queue were never heard
    }
    key_ = std::move(key);
    paths_ = std::move(paths);
    startIndex_ = startIndex;
    cursor_ = 0;
    shuffle_ = shuffle && !isOnlineKey(key_);  // streamed songs are not kept in the shuffle history
    autoplayActive_ = false;
    if (shuffle_) {
        deck_.sync(key_, paths_);
        deck_.rollbackPending(key_);
        if (deck_.unplayedCount(key_) == 0) {
            deck_.resetHistory(key_);  // the last cycle was finished: start a new one
        }
    }
}

void QueueFeeder::clearContext() {
    if (hasContext() && shuffle_) {
        deck_.rollbackPending(key_);
    }
    key_.clear();
    paths_.clear();
    cursor_ = 0;
    startIndex_ = -1;
    autoplayActive_ = false;
}

std::optional<std::string> QueueFeeder::firstTrack() {
    if (!hasContext() || paths_.empty()) {
        return std::nullopt;
    }
    if (shuffle_) {
        if (startIndex_ >= 0 && static_cast<std::size_t>(startIndex_) < paths_.size()) {
            const std::string& chosen = paths_[static_cast<std::size_t>(startIndex_)];
            deck_.confirm(key_, chosen);
            lastStarted_ = chosen;
            return chosen;
        }
        auto drawn = deck_.draw(key_, true);
        if (drawn) {
            deck_.confirm(key_, *drawn);
            lastStarted_ = *drawn;
        }
        return drawn;
    }
    const std::size_t start = startIndex_ >= 0 ? std::min<std::size_t>(static_cast<std::size_t>(startIndex_), paths_.size() - 1) : 0;
    cursor_ = start + 1;
    lastStarted_ = paths_[start];
    return paths_[start];
}

void QueueFeeder::setAutoplay(bool enabled, LibraryProvider provider) {
    autoplay_ = enabled && static_cast<bool>(provider);
    library_ = std::move(provider);
}

void QueueFeeder::setShuffle(bool on, const std::string& currentIn) {
    // The player may not have registered the first track as audible yet; the one we handed out is then the current one.
    const std::string& current = currentIn.empty() ? lastStarted_ : currentIn;
    if (!hasContext() || autoplayActive_ || isOnlineKey(key_)) {
        shuffle_ = on && !isOnlineKey(key_);
        return;
    }
    if (on == shuffle_) {
        return;
    }
    if (on) {
        deck_.sync(key_, paths_);
        deck_.rollbackPending(key_);
        if (!current.empty()) {
            deck_.confirm(key_, current);
        }
        shuffle_ = true;
    } else {
        deck_.rollbackPending(key_);
        shuffle_ = false;
        const auto found = std::find(paths_.begin(), paths_.end(), current);
        cursor_ = found == paths_.end() ? 0 : static_cast<std::size_t>(found - paths_.begin()) + 1;
    }
}

void QueueFeeder::appendPaths(const std::vector<std::string>& more) {
    if (!hasContext() || shuffle_) {
        return;
    }
    // A song already in the list is not added a second time (the same song twice made it appear doubled in the queue).
    for (const std::string& path : more) {
        if (std::find(paths_.begin(), paths_.end(), path) == paths_.end()) {
            paths_.push_back(path);
        }
    }
}

std::optional<std::string> QueueFeeder::nextFromAutoplay() {
    if (isOnlineKey(key_) || !autoplay_ || !library_) {  // online listening never turns into the local library
        return std::nullopt;
    }
    if (!autoplayActive_) {
        std::vector<std::string> everything = library_();
        if (everything.empty()) {
            return std::nullopt;
        }
        if (hasContext() && shuffle_) {
            deck_.rollbackPending(key_);
        }
        key_ = kAutoplayKey;
        paths_ = std::move(everything);
        shuffle_ = true;
        autoplayActive_ = true;
        deck_.sync(key_, paths_);
        deck_.rollbackPending(key_);
    }
    return deck_.draw(key_, true);
}

std::optional<std::string> QueueFeeder::nextTrack() {
    if (!hasContext()) {
        return std::nullopt;
    }
    if (shuffle_) {
        if (auto drawn = deck_.draw(key_, repeat_ == RepeatMode::All || autoplayActive_)) {
            return drawn;
        }
        // Deck exhausted. With tracks still queued (pending) we simply wait for
        // them; once every track has been drawn the context is finished.
        if (deck_.pendingCount(key_) > 0 || autoplayActive_) {
            return std::nullopt;
        }
        return nextFromAutoplay();
    }
    if (cursor_ < paths_.size()) {
        return paths_[cursor_++];
    }
    if (repeat_ == RepeatMode::All && !paths_.empty()) {
        cursor_ = 1;
        return paths_[0];
    }
    return nextFromAutoplay();
}

std::vector<std::string> QueueFeeder::take(std::size_t wanted, const std::string& current) {
    std::vector<std::string> out;
    if (wanted == 0) {
        return out;
    }
    if (repeat_ == RepeatMode::One) {
        if (!current.empty()) {
            out.push_back(current);
        }
        return out;
    }
    while (out.size() < wanted) {
        auto next = nextTrack();
        if (!next) {
            break;
        }
        out.push_back(std::move(*next));
    }
    return out;
}

bool QueueFeeder::refreshMembers(const std::string& key, std::vector<std::string> paths) {
    if (!hasContext() || key != key_) {
        return false;
    }
    // In an in-order context cursor_ is an INDEX, so it must follow the songs, not the numbers: when songs before it
    // are removed (or new ones inserted before it) the same index points at a different song, and the next song
    // would be skipped or repeated. Re-anchor on the last song that was handed out.
    const std::string lastHandedOut =
        (!shuffle_ && cursor_ > 0 && cursor_ <= paths_.size()) ? paths_[cursor_ - 1] : std::string();
    paths_ = std::move(paths);
    if (shuffle_) {
        deck_.sync(key_, paths_);
    } else {
        const auto found = lastHandedOut.empty() ? paths_.end() : std::find(paths_.begin(), paths_.end(), lastHandedOut);
        if (found != paths_.end()) {
            cursor_ = static_cast<std::size_t>(found - paths_.begin()) + 1;
        } else if (cursor_ > paths_.size()) {
            cursor_ = paths_.size();
        }
    }
    return true;
}

void QueueFeeder::trackStarted(const std::string& path) {
    lastStarted_ = path;
    if (hasContext() && shuffle_) {
        deck_.confirm(key_, path);
    }
}

void QueueFeeder::dropped(const std::string& path) {
    if (hasContext() && shuffle_) {
        deck_.confirm(key_, path);
    }
}

void QueueFeeder::discardPending() {
    if (hasContext() && shuffle_) {
        deck_.rollbackPending(key_);
    }
}

void QueueFeeder::rewindInOrder(const std::string& anchor) {
    if (!hasContext() || shuffle_ || autoplayActive_ || anchor.empty()) {
        return;
    }
    const auto found = std::find(paths_.begin(), paths_.end(), anchor);
    if (found != paths_.end()) {
        cursor_ = static_cast<std::size_t>(found - paths_.begin()) + 1;
    }
}

void QueueFeeder::resetHistory() {
    if (hasContext() && shuffle_) {
        deck_.resetHistory(key_);
    }
}

std::size_t QueueFeeder::remainingInOrder() const {
    if (!hasContext() || shuffle_) {
        return 0;
    }
    return cursor_ < paths_.size() ? paths_.size() - cursor_ : 0;
}

} // namespace lyric::core
