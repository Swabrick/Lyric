#include "Lyric/core/ListeningLog.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <fstream>
#include <map>
#include <set>
#include <sstream>

namespace lyric::core {

namespace {

std::string lowerKey(const std::string& s) {
    std::string out;
    for (unsigned char c : s) {
        if (!std::isspace(c) || (!out.empty() && out.back() != ' ')) out.push_back(static_cast<char>(std::isspace(c) ? ' ' : std::tolower(c)));
    }
    while (!out.empty() && out.back() == ' ') out.pop_back();
    return out;
}

std::string clean(std::string s) {  // one line, no tabs
    for (char& c : s) {
        if (c == '\t' || c == '\n' || c == '\r') c = ' ';
    }
    return s;
}

std::vector<std::string> split(const std::string& line) {
    std::vector<std::string> out;
    std::string field;
    std::istringstream in(line);
    while (std::getline(in, field, '\t')) out.push_back(field);
    if (!line.empty() && line.back() == '\t') out.emplace_back();
    return out;
}

}  // namespace

void ListeningLog::trim() {
    if (records_.size() > capacity_) {
        records_.erase(records_.begin(), records_.begin() + static_cast<std::ptrdiff_t>(records_.size() - capacity_));
    }
}

std::size_t ListeningLog::add(PlayRecord record) {
    records_.push_back(std::move(record));
    trim();
    return records_.size() - 1;
}

void ListeningLog::setFraction(std::size_t index, double fraction) {
    if (index < records_.size()) records_[index].fraction = std::clamp(fraction, 0.0, 1.0);
}

void ListeningLog::setAnalysis(std::size_t index, double bpm, double energy) {
    if (index < records_.size()) {
        records_[index].bpm = bpm;
        records_[index].energy = energy;
    }
}

void ListeningLog::setGenre(std::size_t index, const std::string& genre) {
    if (index < records_.size()) records_[index].genre = genre;
}

double ListeningLog::weight(const PlayRecord& r, std::int64_t now) {
    const double base = r.fraction >= 0.6 ? 1.0 : (r.fraction >= 0.25 ? 0.5 : 0.1);
    const double ageDays = std::max<double>(0.0, static_cast<double>(now - r.when) / 86400.0);
    return base * std::pow(0.5, ageDays / 21.0);
}

namespace {
std::vector<Scored> rank(const std::vector<PlayRecord>& records, std::int64_t now, std::size_t limit, bool genres) {
    std::map<std::string, std::pair<std::string, double>> sums;  // lower-case key -> (display name, score)
    for (const PlayRecord& r : records) {
        const std::string& name = genres ? r.genre : r.artist;
        const std::string key = lowerKey(name);
        if (key.empty()) continue;
        auto& entry = sums[key];
        if (entry.first.empty()) entry.first = name;
        entry.second += ListeningLog::weight(r, now);
    }
    std::vector<Scored> out;
    for (auto& [key, value] : sums) out.push_back({value.first, value.second});
    std::sort(out.begin(), out.end(), [](const Scored& a, const Scored& b) { return a.score != b.score ? a.score > b.score : a.name < b.name; });
    if (out.size() > limit) out.resize(limit);
    return out;
}
}  // namespace

std::vector<Scored> ListeningLog::topArtists(std::int64_t now, std::size_t limit) const { return rank(records_, now, limit, false); }
std::vector<Scored> ListeningLog::topGenres(std::int64_t now, std::size_t limit) const { return rank(records_, now, limit, true); }

std::vector<PlayRecord> ListeningLog::recents(std::size_t limit) const {
    std::vector<PlayRecord> out;
    std::set<std::string> seen;
    for (auto it = records_.rbegin(); it != records_.rend() && out.size() < limit; ++it) {
        if (it->id.empty() || !seen.insert(it->id).second) continue;
        out.push_back(*it);
    }
    return out;
}

std::size_t ListeningLog::timesPlayed(const std::string& id) const {
    return static_cast<std::size_t>(std::count_if(records_.begin(), records_.end(), [&](const PlayRecord& r) { return r.id == id; }));
}

bool ListeningLog::save(const std::filesystem::path& path) const {
    std::filesystem::path temp = path;
    temp += ".tmp";
    {
        std::ofstream out(temp, std::ios::binary | std::ios::trunc);
        if (!out) return false;
        out << "LYRICLOG1\n";
        for (const PlayRecord& r : records_) {
            out << r.when << '\t' << clean(r.id) << '\t' << (r.online ? 1 : 0) << '\t' << r.fraction << '\t' << r.bpm << '\t' << r.energy << '\t'
                << clean(r.artist) << '\t' << clean(r.genre) << '\t' << clean(r.title) << '\n';
        }
        if (!out) return false;
    }
    std::error_code error;
    std::filesystem::rename(temp, path, error);  // replaces an existing file
    return !error;
}

bool ListeningLog::load(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    std::string line;
    if (!std::getline(in, line) || line.rfind("LYRICLOG1", 0) != 0) return false;
    std::vector<PlayRecord> loaded;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const std::vector<std::string> f = split(line);
        if (f.size() < 9) continue;
        try {
            PlayRecord r;
            r.when = std::stoll(f[0]);
            r.id = f[1];
            r.online = f[2] == "1";
            r.fraction = std::clamp(std::stod(f[3]), 0.0, 1.0);
            r.bpm = std::stod(f[4]);
            r.energy = std::stod(f[5]);
            r.artist = f[6];
            r.genre = f[7];
            r.title = f[8];
            loaded.push_back(std::move(r));
        } catch (...) {
            continue;  // a damaged line is skipped, never the whole file
        }
    }
    records_ = std::move(loaded);
    trim();
    return true;
}

} // namespace lyric::core
