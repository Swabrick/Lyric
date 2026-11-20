#pragma once

#include <cstddef>
#include <memory>
#include <vector>

namespace lyric::core {

/// A stretch of a song in which a lead vocal is (probably) active.
struct ActivitySegment {
    double startSeconds = 0.0;
    double endSeconds = 0.0;
    float meanProbability = 0.0f;
    float confidence = 0.0f;
};

/// What the analyser could say about one moment of a song. "Unknown" is NOT "silent": a vocal is only declared
/// absent where the detector had enough evidence to say so.
enum class ActivityState { Active, Silent, Unknown };

/// Compact timelines of how likely a lead vocal and a driving percussion part are, one value per `hopSeconds`,
/// each with a confidence. Cheap to keep (a few bytes per 0.2 s) and cheap to query.
///
/// This is a LIGHTWEIGHT estimate (stereo placement, spectral shape, tonality, stability). It cannot separate a
/// singer from an instrument that sounds like one, and it says so through its confidence values.
struct ActivityProfile {
    static constexpr int kVersion = 1;
    static constexpr double kHopSeconds = 0.2;

    double hopSeconds = kHopSeconds;
    std::vector<float> vocal;
    std::vector<float> vocalConfidence;
    std::vector<float> percussion;
    std::vector<float> percussionConfidence;
    bool stereoInformative = true;   ///< false for mono files: centred placement says nothing there

    // Derived (see finalize()).
    std::vector<ActivitySegment> vocalPhrases;
    double firstVocalSeconds = -1.0;     ///< start of the first confident vocal phrase (-1: none found)
    double lastVocalEndSeconds = -1.0;   ///< end of the last confident vocal phrase (-1: none found)
    double vocalCoverage = 0.0;          ///< fraction of the song inside a vocal phrase
    double overallConfidence = 0.0;      ///< how far to trust the vocal timeline as a whole (0..1)

    /// Hysteresis thresholds: a phrase starts above `startThreshold` and ends below `endThreshold`.
    void finalize(float startThreshold = 0.6f, float endThreshold = 0.4f, double minPhraseSeconds = 0.8,
                  double mergeGapSeconds = 0.6, float minConfidence = 0.3f);

    bool empty() const { return vocal.empty(); }
    double durationSeconds() const { return static_cast<double>(vocal.size()) * hopSeconds; }

    /// Vocal state at a time: Active inside a phrase, Silent where the detector is confident there is none,
    /// Unknown where it is not sure.
    ActivityState vocalStateAt(double seconds, float minConfidence = 0.3f) const;
    float vocalAt(double seconds) const;
    float vocalConfidenceAt(double seconds) const;
    float percussionAt(double seconds) const;
    float percussionConfidenceAt(double seconds) const;

    /// Mean over [from, to].
    float meanVocal(double from, double to) const;
    float meanPercussion(double from, double to) const;
    float meanConfidence(double from, double to) const;

    /// The first time at or after `from` at which a vocal phrase is active; -1 when none is.
    double nextVocalStart(double from) const;
    /// The end of the phrase that is active at `at` (or `at` itself when none is).
    double vocalEndFrom(double at) const;
};

/// Short-window features kept while the song is analysed, for finding the bar and phrase structure afterwards.
struct HopFeatures {
    double hopSeconds = 0.0;
    std::vector<float> lowOnset;   ///< per hop: the biggest sudden rise of low-band (kick / bass) energy, in dB (0..24)
    std::vector<float> energyDb;   ///< per hop: the mean level of the window, in dB
};

/// Feeds on decoded audio (any rate, 1 or more channels) and builds the profile of the whole song.
class ActivityExtractor {
public:
    ActivityExtractor(int sampleRate, int channelCount);
    ~ActivityExtractor();

    ActivityExtractor(const ActivityExtractor&) = delete;
    ActivityExtractor& operator=(const ActivityExtractor&) = delete;

    void process(const float* interleaved, std::size_t frameCount);
    ActivityProfile finish();
    /// The per-hop features gathered so far (complete once all the audio has been processed).
    const HopFeatures& hopFeatures() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace lyric::core
