#include "Lyric/core/PhraseAnalysis.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace lyric::core {

namespace {

constexpr int kBeatsPerBar = 4;

double meanOf(const std::vector<float>& v, double hop, double from, double to) {
    if (v.empty() || to <= from) return 0.0;
    const auto a = static_cast<std::size_t>(std::max(0.0, from / hop));
    const auto b = std::min(v.size() - 1, static_cast<std::size_t>(std::max(0.0, to / hop)));
    if (a > b) return 0.0;
    double s = 0.0;
    for (std::size_t i = a; i <= b; ++i) s += v[i];
    return s / static_cast<double>(b - a + 1);
}

struct BarFeature {
    std::array<double, 4> v{};
};

double distance(const BarFeature& a, const BarFeature& b) {
    double d = 0.0;
    for (std::size_t i = 0; i < a.v.size(); ++i) d += (a.v[i] - b.v[i]) * (a.v[i] - b.v[i]);
    return std::sqrt(d);
}

BarFeature averageOf(const std::vector<BarFeature>& bars, std::size_t from, std::size_t to) {
    BarFeature f;
    if (to <= from) return f;
    for (std::size_t i = from; i < to; ++i)
        for (std::size_t k = 0; k < f.v.size(); ++k) f.v[k] += bars[i].v[k];
    for (double& x : f.v) x /= static_cast<double>(to - from);
    return f;
}

}  // namespace

PhraseStructure analyzePhrases(const HopFeatures& f, const ActivityProfile* profile, double opening, double period, double duration) {
    PhraseStructure out;
    if (f.hopSeconds <= 0.0 || f.lowOnset.size() < 16 || period <= 0.2 || period > 2.0 || duration < 8.0 * period * kBeatsPerBar) {
        return out;
    }
    const double hop = f.hopSeconds;

    // ---- the first beat of the bar ----
    std::array<double, kBeatsPerBar> accent{};
    std::array<int, kBeatsPerBar> counts{};
    const long beats = static_cast<long>(std::floor((duration - opening) / period));
    for (long k = 0; k < beats; ++k) {
        const double t = opening + static_cast<double>(k) * period;
        const auto h = static_cast<std::size_t>(std::max(0.0, t / hop));
        if (h + 1 >= f.lowOnset.size()) break;
        // A hit lands within a hop or so of the beat: take the strongest of the hop before, at and after it.
        const double hit = std::max({static_cast<double>(f.lowOnset[h > 0 ? h - 1 : 0]), static_cast<double>(f.lowOnset[h]),
                                     static_cast<double>(f.lowOnset[h + 1])});
        accent[static_cast<std::size_t>(k % kBeatsPerBar)] += hit;
        ++counts[static_cast<std::size_t>(k % kBeatsPerBar)];
    }
    for (int i = 0; i < kBeatsPerBar; ++i) accent[static_cast<std::size_t>(i)] /= std::max(1, counts[static_cast<std::size_t>(i)]);
    const auto best = std::max_element(accent.begin(), accent.end());
    double others = 0.0;
    for (int i = 0; i < kBeatsPerBar; ++i) if (i != best - accent.begin()) others += accent[static_cast<std::size_t>(i)];
    others /= (kBeatsPerBar - 1);
    out.downbeatPhase = static_cast<int>(best - accent.begin());
    out.downbeatConfidence = std::clamp(2.5 * (*best - others) / std::max(1.0, *best + others), 0.0, 1.0);

    // ---- bars, each described by a few numbers ----
    const double barSeconds = period * kBeatsPerBar;
    const double firstBar = opening + out.downbeatPhase * period - std::floor((opening + out.downbeatPhase * period) / barSeconds) * barSeconds;
    std::vector<BarFeature> bars;
    std::vector<double> barStart;
    for (double t = firstBar; t + barSeconds <= duration + 1e-6; t += barSeconds) {
        BarFeature b;
        b.v[0] = meanOf(f.energyDb, hop, t, t + barSeconds) / 12.0;             // level (12 dB ~ one unit)
        b.v[1] = meanOf(f.lowOnset, hop, t, t + barSeconds) / 12.0;             // kick / bass activity
        b.v[2] = profile && !profile->empty() ? profile->meanVocal(t, t + barSeconds) * 1.5 : 0.0;
        b.v[3] = profile && !profile->empty() ? profile->meanPercussion(t, t + barSeconds) : 0.0;
        bars.push_back(b);
        barStart.push_back(t);
    }
    if (bars.size() < 12) {
        return out;
    }

    // ---- the phrase length and offset with the biggest change at its boundaries ----
    // Novelty at bar b: how different the 2 bars after it are from the 2 bars before it (a short window, so a
    // boundary in the middle of a long section does not smear).
    std::vector<double> novelty(bars.size(), 0.0);
    for (std::size_t b = 2; b + 2 <= bars.size(); ++b) {
        novelty[b] = distance(averageOf(bars, b - 2, b), averageOf(bars, b, b + 2));
    }
    double meanNovelty = 0.0;
    for (double n : novelty) meanNovelty += n;
    meanNovelty /= static_cast<double>(novelty.size());

    double bestScore = -1.0;
    int bestLen = 0;
    std::size_t bestOffset = 0;
    for (const int len : {4, 8}) {
        for (std::size_t off = 0; off < static_cast<std::size_t>(len); ++off) {
            double s = 0.0;
            int n = 0;
            for (std::size_t b = off; b < bars.size(); b += static_cast<std::size_t>(len)) {
                s += novelty[b];
                ++n;
            }
            if (n < 2) continue;
            // Longer phrases get a small bonus: a 4-bar grid always catches an 8-bar boundary too.
            const double score = s / n * (len == 8 ? 1.12 : 1.0);
            if (score > bestScore) {
                bestScore = score;
                bestLen = len;
                bestOffset = off;
            }
        }
    }
    if (bestLen == 0) {
        return out;
    }
    out.barsPerPhrase = bestLen;
    out.phraseConfidence = std::clamp((bestScore / std::max(1e-6, meanNovelty) - 1.0) / 1.5, 0.0, 1.0);
    for (std::size_t b = bestOffset; b < bars.size(); b += static_cast<std::size_t>(bestLen)) {
        out.phraseStarts.push_back(barStart[b]);
    }
    return out;
}

}  // namespace lyric::core
