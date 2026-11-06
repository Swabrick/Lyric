#include "Lyric/core/PlayHistory.hpp"

#include <iterator>
#include <utility>

namespace lyric::core {

void PlayHistory::trim() {
    if (entries_.size() > capacity_) {
        entries_.erase(entries_.begin(), entries_.begin() + static_cast<std::ptrdiff_t>(entries_.size() - capacity_));
    }
}

void PlayHistory::push(std::string path) {
    if (path.empty()) {
        return;
    }
    entries_.push_back(std::move(path));
    trim();
}

void PlayHistory::pushAll(const std::vector<std::string>& paths) {
    for (const std::string& path : paths) {
        if (!path.empty()) {
            entries_.push_back(path);
        }
    }
    trim();
}

std::optional<std::string> PlayHistory::popLast() {
    if (entries_.empty()) {
        return std::nullopt;
    }
    std::string last = std::move(entries_.back());
    entries_.pop_back();
    return last;
}

std::vector<std::string> PlayHistory::rewindTo(std::size_t index) {
    if (index >= entries_.size()) {
        return {};
    }
    std::vector<std::string> taken(std::make_move_iterator(entries_.begin() + static_cast<std::ptrdiff_t>(index)),
                                   std::make_move_iterator(entries_.end()));
    entries_.erase(entries_.begin() + static_cast<std::ptrdiff_t>(index), entries_.end());
    return taken;
}

} // namespace lyric::core
