#include "Lyric/core/AnalysisSerialization.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <sstream>
#include <vector>

namespace lyric::core {

namespace {

std::string num(double v) {
    char buf[40];
    std::snprintf(buf, sizeof buf, "%.7g", v);
    return buf;
}
std::string num(const std::optional<double>& v) { return v ? num(*v) : "-"; }

std::string key(const std::optional<KeyEstimate>& k) {
    if (!k) return "-";
    return std::to_string(k->key.tonic) + "," + (k->key.minor ? "1" : "0") + "," + num(k->confidence);
}

std::optional<double> optNum(const std::string& s) {
    if (s == "-" || s.empty()) return std::nullopt;
    return std::strtod(s.c_str(), nullptr);
}

std::optional<KeyEstimate> parseKey(const std::string& s) {
    if (s == "-" || s.empty()) return std::nullopt;
    int tonic = 0, minor = 0;
    double conf = 0.0;
    if (std::sscanf(s.c_str(), "%d,%d,%lf", &tonic, &minor, &conf) != 3 || tonic < 0 || tonic > 11) return std::nullopt;
    KeyEstimate k;
    k.key.tonic = tonic;
    k.key.minor = minor != 0;
    k.confidence = conf;
    return k;
}

// Two 0.2 s values -> one 4-bit digit (0..15).
std::string packTimeline(const std::vector<float>& v) {
    static const char* hex = "0123456789abcdef";
    std::string out;
    for (std::size_t i = 0; i < v.size(); i += 2) {
        const float avg = i + 1 < v.size() ? 0.5f * (v[i] + v[i + 1]) : v[i];
        out.push_back(hex[std::clamp(static_cast<int>(std::lround(avg * 15.0f)), 0, 15)]);
    }
    return out;
}

std::vector<float> unpackTimeline(const std::string& s, std::size_t bins) {
    std::vector<float> v;
    v.reserve(bins);
    for (char c : s) {
        const int d = c >= '0' && c <= '9' ? c - '0' : (c >= 'a' && c <= 'f' ? c - 'a' + 10 : 0);
        const float value = static_cast<float>(d) / 15.0f;
        v.push_back(value);
        v.push_back(value);
    }
    v.resize(bins, 0.0f);
    return v;
}

std::vector<std::string> split(const std::string& s, char sep) {
    std::vector<std::string> parts;
    std::size_t start = 0;
    for (;;) {
        const std::size_t at = s.find(sep, start);
        if (at == std::string::npos) {
            parts.push_back(s.substr(start));
            return parts;
        }
        parts.push_back(s.substr(start, at - start));
        start = at + 1;
    }
}

}  // namespace

std::string serializeAnalysis(const TrackAnalysis& a) {
    std::string profile = "-";
    if (a.musical && !a.musical->empty()) {
        const ActivityProfile& p = *a.musical;
        profile = std::to_string(p.vocal.size()) + ":" + (p.stereoInformative ? "1" : "0") + ":" + packTimeline(p.vocal) + ":" +
                  packTimeline(p.vocalConfidence) + ":" + packTimeline(p.percussion) + ":" + packTimeline(p.percussionConfidence);
    }
    std::string out;
    std::string phrases = "-";
    if (a.downbeatPhase >= 0) {
        phrases = std::to_string(a.downbeatPhase) + ":" + num(a.downbeatConfidence) + ":" + std::to_string(a.barsPerPhrase) + ":" +
                  num(a.phraseConfidence) + ":";
        for (std::size_t i = 0; i < a.phraseStarts.size(); ++i) {
            if (i) phrases += ",";
            char buf[24];
            std::snprintf(buf, sizeof buf, "%.2f", a.phraseStarts[i]);
            phrases += buf;
        }
    }
    const std::string parts[] = {num(a.durationSeconds), num(a.loudnessLufs), num(a.peak), num(a.truePeak), num(a.loudnessRangeLu),
                                 num(a.bpm), num(a.bpmConfidence), num(a.beatPeriodSeconds), num(a.openingBeatSeconds),
                                 num(a.closingBeatSeconds), key(a.openingKey), key(a.closingKey), num(a.activity), num(a.energy), profile,
                                 phrases};
    for (std::size_t i = 0; i < std::size(parts); ++i) {
        if (i) out.push_back(';');
        out += parts[i];
    }
    return out;
}

std::optional<TrackAnalysis> parseAnalysis(const std::string& text) {
    const std::vector<std::string> f = split(text, ';');
    if (f.size() != 16) return std::nullopt;
    TrackAnalysis a;
    a.durationSeconds = std::strtod(f[0].c_str(), nullptr);
    a.loudnessLufs = optNum(f[1]);
    a.peak = std::strtod(f[2].c_str(), nullptr);
    a.truePeak = std::strtod(f[3].c_str(), nullptr);
    a.loudnessRangeLu = optNum(f[4]);
    a.bpm = std::strtod(f[5].c_str(), nullptr);
    a.bpmConfidence = std::strtod(f[6].c_str(), nullptr);
    a.beatPeriodSeconds = std::strtod(f[7].c_str(), nullptr);
    a.openingBeatSeconds = optNum(f[8]);
    a.closingBeatSeconds = optNum(f[9]);
    a.openingKey = parseKey(f[10]);
    a.closingKey = parseKey(f[11]);
    a.activity = std::strtod(f[12].c_str(), nullptr);
    a.energy = std::strtod(f[13].c_str(), nullptr);
    if (a.durationSeconds <= 0.0) return std::nullopt;
    if (f[15] != "-") {
        const std::vector<std::string> q = split(f[15], ':');
        if (q.size() != 5) return std::nullopt;
        a.downbeatPhase = std::atoi(q[0].c_str());
        a.downbeatConfidence = std::strtod(q[1].c_str(), nullptr);
        a.barsPerPhrase = std::atoi(q[2].c_str());
        a.phraseConfidence = std::strtod(q[3].c_str(), nullptr);
        if (!q[4].empty()) {
            for (const std::string& t : split(q[4], ',')) a.phraseStarts.push_back(std::strtod(t.c_str(), nullptr));
        }
    }
    if (f[14] != "-") {
        const std::vector<std::string> p = split(f[14], ':');
        if (p.size() != 6) return std::nullopt;
        const std::size_t bins = static_cast<std::size_t>(std::strtoull(p[0].c_str(), nullptr, 10));
        if (bins == 0 || bins > 100000) return std::nullopt;
        auto profile = std::make_shared<ActivityProfile>();
        profile->stereoInformative = p[1] == "1";
        profile->vocal = unpackTimeline(p[2], bins);
        profile->vocalConfidence = unpackTimeline(p[3], bins);
        profile->percussion = unpackTimeline(p[4], bins);
        profile->percussionConfidence = unpackTimeline(p[5], bins);
        profile->finalize();
        a.musical = std::move(profile);
    }
    return a;
}

}  // namespace lyric::core
