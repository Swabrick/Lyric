#pragma once

#include "Lyric/core/ListeningLog.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lyric::core {

enum class ListeningEventType {
    Started, Progress, Completed, Skipped,
    Liked, Disliked, Saved, RemovedFromLibrary,
    Replayed, AddedToQueue
};

const char* eventTypeName(ListeningEventType type);
std::optional<ListeningEventType> eventTypeFromName(const std::string& name);

/// One thing the listener did with a recording. Events are kept, and every profile is derived from them, so a change
/// to the scoring can be replayed over the whole history.
struct ListeningEvent {
    std::string eventId;
    std::string canonicalTrackId;
    std::string sourceId;          ///< the upload that was played ("yt://...", a path)
    ListeningEventType type = ListeningEventType::Started;
    std::int64_t timestamp = 0;    ///< seconds since 1970
    double listenedFraction = 0.0; ///< 0..1
    std::int64_t listenedMs = 0;
    std::string context;           ///< "radio", "radio:explore", "discovery", "playlist", "search", "library"
    std::string sessionId;

    // What the profile needs to learn from the event (the recording's facts, as far as they were known).
    std::string artist;            ///< folded primary artist
    std::string genre;             ///< canonical genre, "" unknown
    std::string mood;              ///< "" unknown
    double energy = -1.0;          ///< negative unknown
    double bpm = 0.0;              ///< 0 unknown
};

/// What the event says about the listener's liking, from about -3 (explicit dislike) to +2.5 (explicit like / save):
///   started +0.1 (exposure only), a meaningful part heard +0.5, finished +1, replayed +1.2, liked/saved +2.5,
///   queued +0.7, a very early skip -0.6 (not proof of dislike: they may be looking for something else), a skip in
///   the middle -0.25, a late skip about 0, removed from the library -1, explicit dislike -3.
double eventValue(const ListeningEvent& event);

/// An event for a play of the existing log: finished (>= 85 % heard) or skipped, with what the analyser measured.
ListeningEvent eventFromPlay(const PlayRecord& record);

} // namespace lyric::core
