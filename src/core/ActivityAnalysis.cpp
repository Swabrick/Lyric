#include "Lyric/core/ActivityAnalysis.hpp"

#include <algorithm>
#include <cmath>
#include <complex>
#include <numbers>

namespace lyric::core {

namespace {

constexpr int kN = 1024;  // analysis window (no overlap) at the decimated rate

// A small in-place radix-2 FFT (power-of-two sizes). Own implementation so that nothing here depends on a global
// planner and any number of analysers can run on different threads at once.
class Fft {
public:
    explicit Fft(int n) : n_(n), twiddle_(static_cast<std::size_t>(n / 2)), reverse_(static_cast<std::size_t>(n)) {
        for (int i = 0; i < n / 2; ++i) {
            twiddle_[static_cast<std::size_t>(i)] = std::polar(1.0, -2.0 * std::numbers::pi * i / n);
        }
        int bits = 0;
        while ((1 << bits) < n) ++bits;
        for (int i = 0; i < n; ++i) {
            int r = 0;
            for (int b = 0; b < bits; ++b) {
                if (i & (1 << b)) r |= 1 << (bits - 1 - b);
            }
            reverse_[static_cast<std::size_t>(i)] = r;
        }
    }

    void run(std::vector<std::complex<double>>& a) const {
        for (int i = 0; i < n_; ++i) {
            const int r = reverse_[static_cast<std::size_t>(i)];
            if (r > i) std::swap(a[static_cast<std::size_t>(i)], a[static_cast<std::size_t>(r)]);
        }
        for (int len = 2; len <= n_; len <<= 1) {
            const int half = len / 2;
            const int step = n_ / len;
            for (int start = 0; start < n_; start += len) {
                for (int k = 0; k < half; ++k) {
                    const std::complex<double> w = twiddle_[static_cast<std::size_t>(k * step)];
                    const std::complex<double> u = a[static_cast<std::size_t>(start + k)];
                    const std::complex<double> v = a[static_cast<std::size_t>(start + k + half)] * w;
                    a[static_cast<std::size_t>(start + k)] = u + v;
                    a[static_cast<std::size_t>(start + k + half)] = u - v;
                }
            }
        }
    }

private:
    int n_;
    std::vector<std::complex<double>> twiddle_;
    std::vector<int> reverse_;
};

double sigmoid(double z) { return 1.0 / (1.0 + std::exp(-z)); }
double smooth01(double x, double lo, double hi) {
    const double t = std::clamp((x - lo) / (hi - lo), 0.0, 1.0);
    return t * t * (3.0 - 2.0 * t);
}

}  // namespace

struct ActivityExtractor::Impl {
    int channels;
    int factor;           // decimation (box average) toward ~22 kHz
    double rate;          // decimated rate
    Fft fft{kN};
    std::vector<double> window;

    // Decimation accumulators.
    double midAcc = 0.0, sideAcc = 0.0;
    int accCount = 0;

    // The current window being filled.
    std::vector<double> mid, side;
    std::size_t fill = 0;

    // Previous hop's magnitudes (for flux and stability).
    std::vector<double> prevMag;
    bool havePrev = false;
    std::vector<std::complex<double>> work;
    // For onset detection: the last three 256-sample sub-frame energies of the whole signal, of its low part
    // (kick) and of its high part (snare, hats), and the filter memories that split it.
    double subEnergy[3][3] = {};
    double lowState = 0.0, prevMid = 0.0, lowCoef = 0.0;

    // Bin edges.
    int loLow, hiLow, loVoc, hiVoc, loAll, hiAll, loHigh, loTone, hiTone, loFlux, hiLowFlux;

    // Per 0.2 s bin accumulators.
    struct Bin {
        double vocalSum = 0.0, vocalWeight = 0.0, confSum = 0.0, percSum = 0.0, percConfSum = 0.0, count = 0.0;
    };
    std::vector<Bin> bins;
    HopFeatures features;
    double hopSeconds;
    std::size_t hopIndex = 0;
    bool stereo;

    Impl(int sampleRate, int channelCount)
        : channels(std::max(1, channelCount)),
          factor(std::max(1, static_cast<int>(std::lround(sampleRate / 22050.0)))),
          rate(static_cast<double>(sampleRate) / factor),
          window(kN),
          mid(kN),
          side(kN),
          prevMag(kN / 2, 0.0),
          work(kN),
          hopSeconds(static_cast<double>(kN) / rate),
          stereo(channelCount >= 2) {
        for (int i = 0; i < kN; ++i) {
            window[static_cast<std::size_t>(i)] = 0.5 - 0.5 * std::cos(2.0 * std::numbers::pi * i / (kN - 1));
        }
        auto bin = [&](double hz) { return std::clamp(static_cast<int>(std::lround(hz / (rate / kN))), 1, kN / 2 - 1); };
        const double top = std::min(0.45 * rate, 12000.0);
        loLow = bin(30.0);  hiLow = bin(150.0);
        loVoc = bin(250.0); hiVoc = bin(3400.0);
        loAll = bin(30.0);  hiAll = bin(top);
        loHigh = bin(4000.0);
        loTone = bin(120.0); hiTone = bin(2500.0);
        loFlux = bin(30.0); hiLowFlux = bin(200.0);
        lowCoef = std::exp(-2.0 * std::numbers::pi * 150.0 / rate);
    }

    void addHop() {
        // One complex FFT carries both channels: mid in the real part, side in the imaginary part.
        double ms = 0.0;
        for (int i = 0; i < kN; ++i) {
            const auto idx = static_cast<std::size_t>(i);
            ms += mid[idx] * mid[idx] + side[idx] * side[idx];
            work[idx] = {mid[idx] * window[idx], side[idx] * window[idx]};
        }
        ms /= kN;
        fft.run(work);

        // Percussion = sudden rises of energy within the window: how many dB a 256-sample sub-frame jumps above
        // the three before it. A drum hit does it in a few milliseconds; a voice, a pad or a bass note does not.
        // The low band (a one-pole low-pass at 150 Hz) and the top (a first difference) are watched separately too:
        // inside a full mix a kick barely changes the total, but it changes the low band a lot.
        double maxRiseDb = 0.0, lowRiseDb = 0.0;
        for (int sf = 0; sf < kN / 256; ++sf) {
            double e[3] = {0.0, 0.0, 0.0};
            for (int i = sf * 256; i < (sf + 1) * 256; ++i) {
                const auto idx = static_cast<std::size_t>(i);
                e[0] += mid[idx] * mid[idx] + side[idx] * side[idx];
                lowState += (1.0 - lowCoef) * (mid[idx] - lowState);
                e[1] += lowState * lowState;
                const double d = mid[idx] - prevMid;
                prevMid = mid[idx];
                e[2] += d * d;
            }
            for (int band = 0; band < 3; ++band) {
                const double energy = e[band] / 256.0;
                const double before = (subEnergy[band][0] + subEnergy[band][1] + subEnergy[band][2]) / 3.0;
                const double floorE = band == 1 ? 1e-8 : 1e-7;
                if (energy > floorE && before > floorE * 0.01) {
                    const double rise = 10.0 * std::log10(energy / before);
                    maxRiseDb = std::max(maxRiseDb, rise);
                    if (band == 1) lowRiseDb = std::max(lowRiseDb, rise);
                }
                subEnergy[band][0] = subEnergy[band][1];
                subEnergy[band][1] = subEnergy[band][2];
                subEnergy[band][2] = energy;
            }
        }

        std::vector<double> magM(kN / 2, 0.0), magS(kN / 2, 0.0);
        for (int k = 1; k < kN / 2; ++k) {
            const std::complex<double> x = work[static_cast<std::size_t>(k)];
            const std::complex<double> xc = std::conj(work[static_cast<std::size_t>(kN - k)]);
            const std::complex<double> m = (x + xc) * 0.5;
            const std::complex<double> s = (x - xc) * std::complex<double>(0.0, -0.5);
            magM[static_cast<std::size_t>(k)] = std::abs(m);
            magS[static_cast<std::size_t>(k)] = std::abs(s);
        }

        const double levelDb = 10.0 * std::log10(std::max(ms, 1e-12));
        features.hopSeconds = hopSeconds;
        features.lowOnset.push_back(static_cast<float>(std::clamp(lowRiseDb, 0.0, 24.0)));
        features.energyDb.push_back(static_cast<float>(levelDb));
        const double levelConf = smooth01(levelDb, -62.0, -44.0);

        double emVoc = 0.0, esVoc = 0.0, emAll = 0.0;
        for (int k = loVoc; k <= hiVoc; ++k) {
            emVoc += magM[static_cast<std::size_t>(k)] * magM[static_cast<std::size_t>(k)];
            esVoc += magS[static_cast<std::size_t>(k)] * magS[static_cast<std::size_t>(k)];
        }
        for (int k = loAll; k <= hiAll; ++k) {
            emAll += magM[static_cast<std::size_t>(k)] * magM[static_cast<std::size_t>(k)];
        }
        const double eps = 1e-12;
        const double centered = stereo ? emVoc / (emVoc + esVoc + eps) : 0.7;
        const double vocalRatio = emVoc / (emAll + eps);

        // Tonality: how far the 120 Hz - 2.5 kHz spectrum is from noise-flat (harmonic sounds have deep valleys).
        double logSum = 0.0, linSum = 0.0;
        for (int k = loTone; k <= hiTone; ++k) {
            const double p = magM[static_cast<std::size_t>(k)] * magM[static_cast<std::size_t>(k)] + eps;
            logSum += std::log(p);
            linSum += p;
        }
        const double n = hiTone - loTone + 1;
        const double flatness = std::exp(logSum / n) / (linSum / n);
        const double tonal = std::clamp((0.40 - flatness) / 0.38, 0.0, 1.0);

        // Stability of the vocal band against the previous hop, and spectral flux for percussion.
        double dot = 0.0, na = 0.0, nb = 0.0, fluxAll = 0.0, fluxLow = 0.0, magSum = 0.0, lowSum = 0.0;
        double fluxHigh = 0.0, highSum = 0.0;
        for (int k = loAll; k <= hiAll; ++k) {
            const auto idx = static_cast<std::size_t>(k);
            const double cur = magM[idx] + magS[idx];
            const double prev = prevMag[idx];
            if (k >= loVoc && k <= hiVoc) {
                dot += cur * prev;
                na += cur * cur;
                nb += prev * prev;
            }
            const double rise = std::max(0.0, cur - prev);
            fluxAll += rise;
            magSum += cur;
            if (k >= loFlux && k <= hiLowFlux) {
                fluxLow += rise;
                lowSum += cur;
            }
            if (k >= loHigh) {
                fluxHigh += rise;
                highSum += cur;
            }
            prevMag[idx] = cur;
        }
        const double similarity = (na > 0 && nb > 0) ? dot / std::sqrt(na * nb) : 0.0;
        const double stability = havePrev ? std::clamp((similarity - 0.55) / 0.40, 0.0, 1.0) : 0.5;
        const double fluxA = havePrev ? fluxAll / (magSum + eps) : 0.0;
        const double fluxL = havePrev ? fluxLow / (lowSum + eps) : 0.0;
        const double fluxH = havePrev ? fluxHigh / (highSum + eps) : 0.0;
        havePrev = true;

        // Vocal likelihood: centred, concentrated in the vocal band, tonal, steady, and not a drum hit.
        // Drum hits are sudden energy in the low band (kick) or the top band (snare, hats); a voice mostly changes in
        // the middle, so the middle does not count as percussion.
        const double perc = std::clamp(0.9 * fluxL + 0.7 * fluxH + 0.2 * fluxA, 0.0, 1.5);
        const double z = 2.0 * (centered - 0.70) + 3.0 * (tonal - 0.35) + 1.6 * (stability - 0.50) - 2.4 * (perc - 0.35);
        // Two gates the rest cannot talk their way past: the sound has to live in the vocal band at all (a bass note
        // or a hi-hat is not a voice however tonal or steady it is), and, in stereo, has to sit near the centre
        // (a wide pad is not a lead vocal).
        const double bandGate = smooth01(vocalRatio, 0.30, 0.60);
        const double centerGate = stereo ? smooth01(centered, 0.45, 0.70) : 1.0;
        double vocalP = sigmoid(1.3 * z) * bandGate * centerGate;
        double percP = smooth01(maxRiseDb, 4.0, 11.0);
        (void)perc;
        if (levelDb < -62.0) {
            vocalP = 0.0;
            percP = 0.0;
        }
        // Confidence: enough signal, and a decisive answer (a 0.5 is "do not know"); mono files carry less evidence.
        const double decisive = 0.4 + 0.6 * std::abs(2.0 * vocalP - 1.0);
        double vocalConf = levelConf * decisive * (stereo ? 1.0 : 0.8);
        double percConf = levelConf * (0.4 + 0.6 * std::abs(2.0 * percP - 1.0));

        const std::size_t binIndex = static_cast<std::size_t>(static_cast<double>(hopIndex) * hopSeconds / ActivityProfile::kHopSeconds);
        ++hopIndex;
        if (bins.size() <= binIndex) bins.resize(binIndex + 1);
        Bin& b = bins[binIndex];
        const double w = std::max(levelConf, 1e-3);
        b.vocalSum += vocalP * w;
        b.vocalWeight += w;
        b.confSum += vocalConf;
        b.percSum = std::max(b.percSum, percP);  // a drum hit anywhere in the bin makes the bin percussive
        b.percConfSum += percConf;
        b.count += 1.0;
    }

    void pushDecimated(double m, double s) {
        mid[fill] = m;
        side[fill] = s;
        if (++fill == static_cast<std::size_t>(kN)) {
            addHop();
            fill = 0;
        }
    }
};

ActivityExtractor::ActivityExtractor(int sampleRate, int channelCount)
    : impl_(std::make_unique<Impl>(sampleRate, channelCount)) {}
ActivityExtractor::~ActivityExtractor() = default;

void ActivityExtractor::process(const float* interleaved, std::size_t frameCount) {
    Impl& s = *impl_;
    const std::size_t ch = static_cast<std::size_t>(s.channels);
    for (std::size_t f = 0; f < frameCount; ++f) {
        const float* frame = interleaved + f * ch;
        double m, side = 0.0;
        if (ch >= 2) {
            m = 0.5 * (static_cast<double>(frame[0]) + frame[1]);
            side = 0.5 * (static_cast<double>(frame[0]) - frame[1]);
        } else {
            m = frame[0];
        }
        s.midAcc += m;
        s.sideAcc += side;
        if (++s.accCount == s.factor) {
            s.pushDecimated(s.midAcc / s.factor, s.sideAcc / s.factor);
            s.midAcc = s.sideAcc = 0.0;
            s.accCount = 0;
        }
    }
}

const HopFeatures& ActivityExtractor::hopFeatures() const {
    return impl_->features;
}

ActivityProfile ActivityExtractor::finish() {
    Impl& s = *impl_;
    ActivityProfile p;
    p.stereoInformative = s.stereo;
    const std::size_t n = s.bins.size();
    p.vocal.resize(n);
    p.vocalConfidence.resize(n);
    p.percussion.resize(n);
    p.percussionConfidence.resize(n);
    for (std::size_t i = 0; i < n; ++i) {
        const auto& b = s.bins[i];
        p.vocal[i] = b.vocalWeight > 0 ? static_cast<float>(b.vocalSum / b.vocalWeight) : 0.0f;
        p.vocalConfidence[i] = b.count > 0 ? static_cast<float>(b.confSum / b.count) : 0.0f;
        p.percussion[i] = static_cast<float>(b.percSum);
        p.percussionConfidence[i] = b.count > 0 ? static_cast<float>(b.percConfSum / b.count) : 0.0f;
    }
    // A little smoothing across neighbouring bins (a vocal does not flicker on and off every 200 ms).
    auto smooth = [](std::vector<float>& v) {
        if (v.size() < 3) return;
        std::vector<float> out(v.size());
        for (std::size_t i = 0; i < v.size(); ++i) {
            const float a = v[i > 0 ? i - 1 : i];
            const float c = v[i + 1 < v.size() ? i + 1 : i];
            out[i] = 0.25f * a + 0.5f * v[i] + 0.25f * c;
        }
        v = std::move(out);
    };
    smooth(p.vocal);
    // Percussion is judged over about a second (a groove, not a single hit): a short sliding mean.
    if (p.percussion.size() > 5) {
        std::vector<float> out(p.percussion.size());
        for (std::size_t i = 0; i < p.percussion.size(); ++i) {
            double acc = 0.0;
            int n = 0;
            for (long d = -2; d <= 2; ++d) {
                const long j = static_cast<long>(i) + d;
                if (j >= 0 && j < static_cast<long>(p.percussion.size())) { acc += p.percussion[static_cast<std::size_t>(j)]; ++n; }
            }
            out[i] = static_cast<float>(acc / n);
        }
        p.percussion = std::move(out);
    }
    p.finalize();
    return p;
}

// ------------------------------------------------------------------------------------------------ profile

void ActivityProfile::finalize(float startThreshold, float endThreshold, double minPhraseSeconds, double mergeGapSeconds,
                               float minConfidence) {
    vocalPhrases.clear();
    firstVocalSeconds = lastVocalEndSeconds = -1.0;
    vocalCoverage = 0.0;
    overallConfidence = 0.0;
    if (vocal.empty()) {
        return;
    }
    // Hysteresis: start above the high threshold, stop below the low one (and not while the detector is unsure).
    std::vector<ActivitySegment> raw;
    bool inPhrase = false;
    ActivitySegment current;
    double probSum = 0.0, confSum = 0.0;
    std::size_t count = 0;
    for (std::size_t i = 0; i < vocal.size(); ++i) {
        const double t = static_cast<double>(i) * hopSeconds;
        const bool confident = vocalConfidence[i] >= minConfidence;
        if (!inPhrase) {
            if (confident && vocal[i] >= startThreshold) {
                inPhrase = true;
                current = {t, t + hopSeconds, 0.0f, 0.0f};
                probSum = confSum = 0.0;
                count = 0;
            }
        }
        if (inPhrase) {
            // A phrase ends when the vocal evidence drops away: below the low threshold, whether the detector is
            // "sure" about it or simply hears nothing (a silent gap has no confidence at all).
            if (vocal[i] < endThreshold) {
                inPhrase = false;
                current.endSeconds = t;
                current.meanProbability = count ? static_cast<float>(probSum / count) : 0.0f;
                current.confidence = count ? static_cast<float>(confSum / count) : 0.0f;
                raw.push_back(current);
            } else {
                current.endSeconds = t + hopSeconds;
                probSum += vocal[i];
                confSum += vocalConfidence[i];
                ++count;
            }
        }
    }
    if (inPhrase) {
        current.meanProbability = count ? static_cast<float>(probSum / count) : 0.0f;
        current.confidence = count ? static_cast<float>(confSum / count) : 0.0f;
        raw.push_back(current);
    }
    // Merge phrases separated by a breath, drop blips.
    for (const ActivitySegment& seg : raw) {
        if (!vocalPhrases.empty() && seg.startSeconds - vocalPhrases.back().endSeconds <= mergeGapSeconds) {
            ActivitySegment& last = vocalPhrases.back();
            const double a = last.endSeconds - last.startSeconds;
            const double b = seg.endSeconds - seg.startSeconds;
            last.meanProbability = static_cast<float>((last.meanProbability * a + seg.meanProbability * b) / (a + b));
            last.confidence = static_cast<float>((last.confidence * a + seg.confidence * b) / (a + b));
            last.endSeconds = seg.endSeconds;
        } else {
            vocalPhrases.push_back(seg);
        }
    }
    std::erase_if(vocalPhrases, [&](const ActivitySegment& s) { return s.endSeconds - s.startSeconds < minPhraseSeconds; });

    double covered = 0.0;
    for (const ActivitySegment& s : vocalPhrases) covered += s.endSeconds - s.startSeconds;
    const double total = durationSeconds();
    vocalCoverage = total > 0 ? covered / total : 0.0;
    if (!vocalPhrases.empty()) {
        firstVocalSeconds = vocalPhrases.front().startSeconds;
        lastVocalEndSeconds = vocalPhrases.back().endSeconds;
    }
    double cs = 0.0;
    for (float c : vocalConfidence) cs += c;
    overallConfidence = cs / static_cast<double>(vocalConfidence.size());
}

namespace {
std::size_t indexOf(const ActivityProfile& p, double seconds) {
    if (p.vocal.empty()) return 0;
    const double i = std::floor(std::max(0.0, seconds) / p.hopSeconds);
    return static_cast<std::size_t>(std::min<double>(i, static_cast<double>(p.vocal.size() - 1)));
}
float meanOf(const std::vector<float>& v, const ActivityProfile& p, double from, double to) {
    if (v.empty() || to < from) return 0.0f;
    const std::size_t a = indexOf(p, from), b = indexOf(p, to);
    double s = 0.0;
    for (std::size_t i = a; i <= b; ++i) s += v[i];
    return static_cast<float>(s / static_cast<double>(b - a + 1));
}
}  // namespace

float ActivityProfile::vocalAt(double seconds) const { return vocal.empty() ? 0.0f : vocal[indexOf(*this, seconds)]; }
float ActivityProfile::vocalConfidenceAt(double seconds) const { return vocal.empty() ? 0.0f : vocalConfidence[indexOf(*this, seconds)]; }
float ActivityProfile::percussionAt(double seconds) const { return percussion.empty() ? 0.0f : percussion[indexOf(*this, seconds)]; }
float ActivityProfile::percussionConfidenceAt(double seconds) const { return percussion.empty() ? 0.0f : percussionConfidence[indexOf(*this, seconds)]; }
float ActivityProfile::meanVocal(double from, double to) const { return meanOf(vocal, *this, from, to); }
float ActivityProfile::meanPercussion(double from, double to) const { return meanOf(percussion, *this, from, to); }
float ActivityProfile::meanConfidence(double from, double to) const { return meanOf(vocalConfidence, *this, from, to); }

ActivityState ActivityProfile::vocalStateAt(double seconds, float minConfidence) const {
    if (vocal.empty()) return ActivityState::Unknown;
    for (const ActivitySegment& s : vocalPhrases) {
        if (seconds >= s.startSeconds && seconds < s.endSeconds) return ActivityState::Active;
    }
    return vocalConfidenceAt(seconds) >= minConfidence ? ActivityState::Silent : ActivityState::Unknown;
}

double ActivityProfile::nextVocalStart(double from) const {
    for (const ActivitySegment& s : vocalPhrases) {
        if (s.endSeconds > from) return std::max(from, s.startSeconds);
    }
    return -1.0;
}

double ActivityProfile::vocalEndFrom(double at) const {
    for (const ActivitySegment& s : vocalPhrases) {
        if (at >= s.startSeconds && at < s.endSeconds) return s.endSeconds;
    }
    return at;
}

}  // namespace lyric::core
