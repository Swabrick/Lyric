#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace lyric::visual {

struct Rgb {
    std::uint8_t r = 0;
    std::uint8_t g = 0;
    std::uint8_t b = 0;

    friend bool operator==(const Rgb&, const Rgb&) = default;
};

/// One dominant colour and how much of the image it represents.
struct Swatch {
    Rgb colour;
    double share = 0.0;  ///< Fraction of the sampled pixels, 0..1.
};

struct PaletteOptions {
    int clusterCount = 4;          ///< How many swatches to extract.
    int maxIterations = 50;        ///< Safety cap on refinement rounds.
    double convergenceDistance = 0.5;  ///< Stop when no centre moves more than this (RGB units).
    std::uint32_t seed = 12345;    ///< Same seed + same pixels = same palette.
};

struct PaletteResult {
    /// Sorted by share, largest first. May hold FEWER than clusterCount
    /// swatches if the image has fewer distinct colours.
    std::vector<Swatch> swatches;

    int iterations = 0;       ///< Refinement rounds actually run.
    bool converged = false;   ///< False only if maxIterations was hit first.
};

/// K-Means clustering of pixel colours (Module 5: album-art palette).
///
/// 1. Pick `clusterCount` starting colours with k-means++ (spread out, so
///    results are stable).
/// 2. Assign every pixel to its nearest centre.
/// 3. Move each centre to the average of its pixels.
/// 4. Repeat 2-3 until the centres stop moving.
///
/// Distances are plain Euclidean distance in RGB. Pass a SAMPLE of the
/// image (see samplePixelsRgba), not every pixel - ~10,000 is plenty.
PaletteResult extractPalette(const std::vector<Rgb>& pixels, const PaletteOptions& options = {});

/// Picks up to `maxSamples` evenly spread pixels out of an 8-bit RGBA
/// image (4 bytes per pixel, rows tightly packed - what QImage::Format_RGBA8888
/// gives you). Fully transparent pixels are skipped.
std::vector<Rgb> samplePixelsRgba(const std::uint8_t* rgba, int width, int height,
                                  std::size_t maxSamples = 10000);

} // namespace lyric::visual
