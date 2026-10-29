#pragma once

#include <utility>

namespace lyric::core {

/// Weaves two lists into one so that, however far you read, about `primaryPercent` of what you
/// have seen came from `primary` (the rest from `secondary`). The order inside each list is kept,
/// and when one list runs out the other simply continues. Used by Discover to lean the home feed
/// towards music (60 %) while still showing general YouTube shelves (40 %).
///
/// With primaryPercent = 60 the pattern begins P S P S P  P S P S P ... (P = primary).
/// Works on any list type with size(), operator[], reserve() and push_back() (std::vector, QList).
template <typename Container>
Container weaveByRatio(Container primary, Container secondary, int primaryPercent) {
    if (primaryPercent < 0) primaryPercent = 0;
    if (primaryPercent > 100) primaryPercent = 100;
    Container out;
    out.reserve(primary.size() + secondary.size());
    using Size = decltype(primary.size());
    Size i = 0;
    Size j = 0;
    while (i < primary.size() || j < secondary.size()) {
        bool takePrimary;
        if (i >= primary.size()) {
            takePrimary = false;
        } else if (j >= secondary.size()) {
            takePrimary = true;
        } else if (primaryPercent == 0) {
            takePrimary = false;
        } else {
            // Take from `primary` while its share of what is already out is at or below the target.
            takePrimary = static_cast<long long>(i) * 100 <= static_cast<long long>(primaryPercent) * static_cast<long long>(i + j);
        }
        if (takePrimary) {
            out.push_back(std::move(primary[i++]));
        } else {
            out.push_back(std::move(secondary[j++]));
        }
    }
    return out;
}

} // namespace lyric::core
