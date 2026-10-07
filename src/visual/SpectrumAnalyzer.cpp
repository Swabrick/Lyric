#include "Lyric/visual/SpectrumAnalyzer.hpp"

#include <fftw3.h>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace lyric::visual {

namespace {

// RAII holders so FFTW memory/plans are always released.
struct FftwFree {
    void operator()(void* p) const { fftw_free(p); }
};
struct FftwPlanDestroy {
    void operator()(fftw_plan_s* plan) const { fftw_destroy_plan(plan); }
};

} // namespace

struct SpectrumAnalyzer::Impl {
    int sampleRate;
    SpectrumOptions options;

    std::vector<float> ring;        // newest samples, circular
    std::size_t writeIndex = 0;     // next slot to write
    std::vector<double> window;     // Hann window coefficients
    double windowSum = 0.0;

    std::unique_ptr<double, FftwFree> fftInput;
    std::unique_ptr<fftw_complex, FftwFree> fftOutput;
    std::unique_ptr<fftw_plan_s, FftwPlanDestroy> plan;

    // Band k covers FFT bins [firstBin[k], endBin[k]).
    std::vector<std::size_t> firstBin;
    std::vector<std::size_t> endBin;
    std::vector<double> centres;
    std::vector<float> bars;

    Impl(int rate, const SpectrumOptions& opts) : sampleRate(rate), options(opts) {
        const std::size_t n = options.fftSize;
        ring.assign(n, 0.0f);
        window.resize(n);
        for (std::size_t i = 0; i < n; ++i) {
            window[i] = 0.5 * (1.0 - std::cos(2.0 * std::numbers::pi * static_cast<double>(i) /
                                              static_cast<double>(n)));
            windowSum += window[i];
        }

        fftInput.reset(static_cast<double*>(fftw_malloc(sizeof(double) * n)));
        fftOutput.reset(static_cast<fftw_complex*>(fftw_malloc(sizeof(fftw_complex) * (n / 2 + 1))));
        plan.reset(fftw_plan_dft_r2c_1d(static_cast<int>(n), fftInput.get(), fftOutput.get(),
                                        FFTW_ESTIMATE));

        buildBands();
        bars.assign(options.bandCount, 0.0f);
    }

    void buildBands() {
        const std::size_t bands = options.bandCount;
        const std::size_t maxBin = options.fftSize / 2;
        const double binHz = static_cast<double>(sampleRate) / static_cast<double>(options.fftSize);
        const double ratio = options.maxFrequency / options.minFrequency;

        firstBin.resize(bands);
        endBin.resize(bands);
        centres.resize(bands);

        for (std::size_t k = 0; k < bands; ++k) {
            const double lowHz = options.minFrequency *
                                 std::pow(ratio, static_cast<double>(k) / static_cast<double>(bands));
            const double highHz = options.minFrequency *
                                  std::pow(ratio, static_cast<double>(k + 1) / static_cast<double>(bands));
            centres[k] = std::sqrt(lowHz * highHz);

            std::size_t first = static_cast<std::size_t>(std::lround(lowHz / binHz));
            std::size_t end = static_cast<std::size_t>(std::lround(highHz / binHz));
            first = std::clamp<std::size_t>(first, 1, maxBin - 1);  // skip DC bin
            end = std::clamp<std::size_t>(end, first + 1, maxBin);
            firstBin[k] = first;
            endBin[k] = end;
        }
    }
};

SpectrumAnalyzer::SpectrumAnalyzer(int sampleRate, SpectrumOptions options)
    : impl_(std::make_unique<Impl>(sampleRate, options)) {}

SpectrumAnalyzer::~SpectrumAnalyzer() = default;

void SpectrumAnalyzer::push(const float* interleaved, std::size_t frameCount, int channelCount) {
    Impl& s = *impl_;
    const auto channels = static_cast<std::size_t>(channelCount);
    if (interleaved == nullptr || channels == 0) {
        return;
    }

    for (std::size_t frame = 0; frame < frameCount; ++frame) {
        float mono = 0.0f;
        for (std::size_t ch = 0; ch < channels; ++ch) {
            mono += interleaved[frame * channels + ch];
        }
        s.ring[s.writeIndex] = mono / static_cast<float>(channels);
        s.writeIndex = (s.writeIndex + 1) % s.ring.size();
    }
}

const std::vector<float>& SpectrumAnalyzer::update() {
    Impl& s = *impl_;
    const std::size_t n = s.options.fftSize;

    // Oldest sample is at writeIndex; read the ring in chronological order.
    double* input = s.fftInput.get();
    for (std::size_t i = 0; i < n; ++i) {
        input[i] = static_cast<double>(s.ring[(s.writeIndex + i) % n]) * s.window[i];
    }
    fftw_execute(s.plan.get());

    const fftw_complex* spectrum = s.fftOutput.get();
    for (std::size_t k = 0; k < s.bars.size(); ++k) {
        double peak = 0.0;
        for (std::size_t bin = s.firstBin[k]; bin < s.endBin[k]; ++bin) {
            const double re = spectrum[bin][0];
            const double im = spectrum[bin][1];
            // x2 because a real signal's energy is split between positive
            // and negative frequencies; / windowSum so a sine of amplitude
            // A gives magnitude A.
            peak = std::max(peak, 2.0 * std::sqrt(re * re + im * im) / s.windowSum);
        }

        const double db = 20.0 * std::log10(std::max(peak, 1e-9));
        const double level = std::clamp((db - s.options.floorDb) / -s.options.floorDb, 0.0, 1.0);

        // Rise instantly, fall gradually.
        s.bars[k] = std::max(static_cast<float>(level),
                             s.bars[k] * static_cast<float>(s.options.decay));
    }
    return s.bars;
}

const std::vector<double>& SpectrumAnalyzer::bandCenterFrequencies() const {
    return impl_->centres;
}

void SpectrumAnalyzer::reset() {
    std::fill(impl_->ring.begin(), impl_->ring.end(), 0.0f);
    impl_->writeIndex = 0;
    std::fill(impl_->bars.begin(), impl_->bars.end(), 0.0f);
}

} // namespace lyric::visual
