#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

namespace lyric::core {

/// One song that was played (or started and skipped).
struct PlayRecord {
    std::int64_t when = 0;     ///< seconds since 1970
    std::string id;            ///< the song's address ("yt://...", or a file path)
    std::string title;
    std::string artist;
    std::string genre;         ///< canonical name, "" when unknown
    bool online = false;
    double fraction = 0.0;     ///< how much of the song was heard, 0..1
    double bpm = 0.0;          ///< 0 = not measured
    double energy = -1.0;      ///< negative = not measured
};

struct Scored {
    std::string name;
    double score = 0.0;
};

/// What the listener plays, kept so that Discover and the mixes can follow their taste.
///
/// Learning rule: a song heard to the end counts fully, one abandoned early counts a little (the
/// listener skipped it), and everything fades with age (half as much every three weeks). Nothing here
/// touches the network or the disk except load/save of a plain text file.
class ListeningLog {
public:
    explicit ListeningLog(std::size_t capacity = 4000) : capacity_(capacity == 0 ? 1 : capacity) {}

    /// A song has started. Returns its index (for the updates below).
    std::size_t add(PlayRecord record);
    /// How much of the song at `index` was heard (called when the next song starts).
    void setFraction(std::size_t index, double fraction);
    /// Tempo and energy arrive from the analyzer a little later.
    void setAnalysis(std::size_t index, double bpm, double energy);
    void setGenre(std::size_t index, const std::string& genre);

    const std::vector<PlayRecord>& records() const { return records_; }
    std::size_t size() const { return records_.size(); }
    bool empty() const { return records_.empty(); }
    void clear() { records_.clear(); }

    /// The artists (and genres) the listener likes most, best first.
    std::vector<Scored> topArtists(std::int64_t now, std::size_t limit) const;
    std::vector<Scored> topGenres(std::int64_t now, std::size_t limit) const;

    /// The latest distinct songs, newest first (a song heard 5 times appears once).
    std::vector<PlayRecord> recents(std::size_t limit) const;

    /// How many times a song was played, and how many of those it was finished (>= 60 %).
    std::size_t timesPlayed(const std::string& id) const;

    bool save(const std::filesystem::path& path) const;
    bool load(const std::filesystem::path& path);

    /// The weight of one play at time `now` (public for tests).
    static double weight(const PlayRecord& record, std::int64_t now);

private:
    void trim();

    std::size_t capacity_;
    std::vector<PlayRecord> records_;
};

} // namespace lyric::core
