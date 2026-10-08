#include "Lyric/core/KeyAnalyzer.hpp"

#include "Fft.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstdlib>

namespace lyric::core {

namespace {

constexpr std::size_t kFrameSize = 4096;
constexpr std::size_t kHop = 2048;
constexpr double kMinFrequency = 110.0;   // below this, semitones are too close for the FFT to separate
constexpr double kMaxFrequency = 2000.0;  // above this, mostly overtones rather than notes

// Krumhansl-Kessler key profiles, starting at the tonic.
constexpr std::array<double, 12> kMajorProfile = {6.35, 2.23, 3.48, 2.33, 4.38, 4.09,
                                                  2.52, 5.19, 2.39, 3.66, 2.29, 2.88};
constexpr std::array<double, 12> kMinorProfile = {6.33, 2.68, 3.52, 5.38, 2.60, 3.53,
                                                  2.54, 4.75, 3.98, 2.69, 3.34, 3.17};

constexpr std::array<const char*, 12> kNoteNames = {"C",  "C#", "D",  "D#", "E",  "F",
                                                    "F#", "G",  "G#", "A",  "A#", "B"};

double pearson(const std::array<double, 12>& a, const std::array<double, 12>& b) {
    double meanA = 0.0;
    double meanB = 0.0;
    for (std::size_t i = 0; i < 12; ++i) {
        meanA += a[i];
        meanB += b[i];
    }
    meanA /= 12.0;
    meanB /= 12.0;

    double covariance = 0.0;
    double varianceA = 0.0;
    double varianceB = 0.0;
    for (std::size_t i = 0; i < 12; ++i) {
        covariance += (a[i] - meanA) * (b[i] - meanB);
        varianceA += (a[i] - meanA) * (a[i] - meanA);
        varianceB += (b[i] - meanB) * (b[i] - meanB);
    }
    const double denominator = std::sqrt(varianceA * varianceB);
    return denominator > 1e-12 ? covariance / denominator : 0.0;
}

// Camelot number (1-12) of a MAJOR key with this tonic. Each step of a fifth
// (7 semitones) moves one number round the wheel, and C major is 8.
int camelotNumberOfMajor(int tonic) {
    // 7 is its own inverse mod 12, so (tonic * 7) is "how many fifths up from C".
    return ((7 + (tonic * 7) % 12) % 12) + 1;
}

} // namespace

std::string MusicalKey::name() const {
    return std::string(kNoteNames[static_cast<std::size_t>(tonic)]) + (minor ? " minor" : " major");
}

std::string MusicalKey::camelot() const {
    // A minor key shares its Camelot number with its relative major, which
    // sits three semitones higher.
    const int majorTonic = minor ? (tonic + 3) % 12 : tonic;
    return std::to_string(camelotNumberOfMajor(majorTonic)) + (minor ? "A" : "B");
}

bool harmonicallyCompatible(const MusicalKey& a, const MusicalKey& b) {
    const int numberA = camelotNumberOfMajor(a.minor ? (a.tonic + 3) % 12 : a.tonic);
    const int numberB = camelotNumberOfMajor(b.minor ? (b.tonic + 3) % 12 : b.tonic);

    if (a.minor == b.minor) {
        const int distance = std::abs(numberA - numberB);
        return distance == 0 || distance == 1 || distance == 11;  // 12 and 1 are neighbours
    }
    return numberA == numberB;  // relative major/minor pair
}

std::optional<KeyEstimate> estimateKey(const std::vector<float>& mono, double sampleRate) {
    if (mono.size() < kFrameSize + kHop) {
        return std::nullopt;
    }

    static const detail::Fft fft(kFrameSize);
    static const std::vector<double> window = detail::makeHannWindow(kFrameSize);

    // Which note name (0-11) each FFT bin belongs to; -1 = outside the range.
    const double binHz = sampleRate / static_cast<double>(kFrameSize);
    std::vector<int> binNote(kFrameSize / 2, -1);
    for (std::size_t k = 1; k < kFrameSize / 2; ++k) {
        const double frequency = static_cast<double>(k) * binHz;
        if (frequency < kMinFrequency || frequency > kMaxFrequency) {
            continue;
        }
        const double midi = 69.0 + 12.0 * std::log2(frequency / 440.0);
        const int note = static_cast<int>(std::lround(midi));
        binNote[k] = ((note % 12) + 12) % 12;
    }

    std::array<double, 12> chroma{};
    std::vector<std::complex<double>> buffer(kFrameSize);
    const std::size_t frameCount = (mono.size() - kFrameSize) / kHop + 1;

    for (std::size_t frame = 0; frame < frameCount; ++frame) {
        const float* samples = mono.data() + frame * kHop;
        for (std::size_t i = 0; i < kFrameSize; ++i) {
            buffer[i] = {static_cast<double>(samples[i]) * window[i], 0.0};
        }
        fft.forward(buffer.data());

        std::array<double, 12> frameChroma{};
        double total = 0.0;
        for (std::size_t k = 1; k < kFrameSize / 2; ++k) {
            if (binNote[k] < 0) {
                continue;
            }
            const double magnitude = std::abs(buffer[k]);
            frameChroma[static_cast<std::size_t>(binNote[k])] += magnitude;
            total += magnitude;
        }
        if (total < 1e-6) {
            continue;  // silent frame
        }
        // Normalise each frame so loud passages don't drown out quiet ones.
        for (std::size_t n = 0; n < 12; ++n) {
            chroma[n] += frameChroma[n] / total;
        }
    }

    double chromaTotal = 0.0;
    for (double v : chroma) {
        chromaTotal += v;
    }
    if (chromaTotal < 1e-9) {
        return std::nullopt;
    }

    // Compare against all 24 rotated profiles.
    double best = -2.0;
    double second = -2.0;
    MusicalKey bestKey;
    for (int tonic = 0; tonic < 12; ++tonic) {
        for (const bool minor : {false, true}) {
            const auto& profile = minor ? kMinorProfile : kMajorProfile;
            std::array<double, 12> rotated{};
            for (std::size_t i = 0; i < 12; ++i) {
                rotated[(i + static_cast<std::size_t>(tonic)) % 12] = profile[i];
            }
            const double score = pearson(chroma, rotated);
            if (score > best) {
                second = best;
                best = score;
                bestKey = MusicalKey{tonic, minor};
            } else if (score > second) {
                second = score;
            }
        }
    }

    KeyEstimate estimate;
    estimate.key = bestKey;
    estimate.confidence = std::clamp((best - second) * 6.0, 0.0, 1.0);
    return estimate;
}

} // namespace lyric::core
