#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace lyric::core {

/// The songs that have already played, oldest first: what "Previous" walks back through and what
/// the queue list keeps showing above the playing song, so nothing disappears once it has been heard.
///
/// It is a plain list with a size limit (the oldest entries fall off). The same song may appear
/// more than once (a repeat, or two visits to it).
class PlayHistory {
public:
    explicit PlayHistory(std::size_t capacity = 500) : capacity_(capacity == 0 ? 1 : capacity) {}

    /// A song that has just been left behind.
    void push(std::string path);
    /// Songs jumped over (the user chose one further down the list): added in order, as if they had played.
    void pushAll(const std::vector<std::string>& paths);

    /// Takes the most recent entry out (for "Previous"). Empty history gives nullopt.
    std::optional<std::string> popLast();

    /// Going back to entry `index` (0 = the oldest): removes it and every later entry and returns
    /// them in the order they played. They become the front of the new play order. An index past the
    /// end gives an empty list and changes nothing.
    std::vector<std::string> rewindTo(std::size_t index);

    const std::vector<std::string>& entries() const { return entries_; }
    std::size_t size() const { return entries_.size(); }
    bool empty() const { return entries_.empty(); }
    void clear() { entries_.clear(); }
    std::size_t capacity() const { return capacity_; }

private:
    void trim();

    std::size_t capacity_;
    std::vector<std::string> entries_;
};

} // namespace lyric::core
