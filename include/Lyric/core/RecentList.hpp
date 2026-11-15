#pragma once

#include <algorithm>
#include <cstddef>
#include <utility>

namespace lyric::core {

/// How many recent searches the search dropdown remembers.
constexpr std::size_t kMaxRecentSearches = 15;

/// Adds `item` to a most-recent-first list and keeps it to `maxSize` entries, first in, first out: the OLDEST entry
/// (the one at the back) is the one dropped when the list grows past the limit. An entry that is already in the
/// list (`same(a, b)`) is moved to the front instead of being added twice, so searching the same thing again
/// refreshes it rather than using up a slot.
template <class Container, class Item, class Same>
void pushRecentFifo(Container& list, Item item, Same same, std::size_t maxSize = kMaxRecentSearches) {
    for (auto it = list.begin(); it != list.end();) {
        if (same(*it, item)) {
            it = list.erase(it);
        } else {
            ++it;
        }
    }
    list.insert(list.begin(), std::move(item));
    while (static_cast<std::size_t>(list.size()) > maxSize) {
        list.erase(list.end() - 1);
    }
}

}  // namespace lyric::core
