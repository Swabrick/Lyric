#include "Lyric/visual/KMeans.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <random>

namespace lyric::visual {

namespace {

using Point = std::array<double, 3>;

Point toPoint(const Rgb& c) {
    return {static_cast<double>(c.r), static_cast<double>(c.g), static_cast<double>(c.b)};
}

double squaredDistance(const Point& a, const Point& b) {
    const double dr = a[0] - b[0];
    const double dg = a[1] - b[1];
    const double db = a[2] - b[2];
    return dr * dr + dg * dg + db * db;
}

std::uint8_t toByte(double value) {
    return static_cast<std::uint8_t>(std::lround(std::clamp(value, 0.0, 255.0)));
}

// Uniform number in [0,1) built directly from the Mersenne Twister's raw
// output. (std::uniform_real_distribution may give different numbers on
// different standard libraries; this is identical everywhere.)
double nextUnit(std::mt19937& rng) {
    return static_cast<double>(rng()) / (static_cast<double>(std::mt19937::max()) + 1.0);
}

std::size_t nearestCentre(const Point& p, const std::vector<Point>& centres) {
    std::size_t best = 0;
    double bestDistance = std::numeric_limits<double>::max();
    for (std::size_t i = 0; i < centres.size(); ++i) {
        const double d = squaredDistance(p, centres[i]);
        if (d < bestDistance) {
            bestDistance = d;
            best = i;
        }
    }
    return best;
}

// k-means++: first centre is random; each next one is picked with
// probability proportional to its squared distance from the nearest centre
// already chosen, so the starting colours are well spread out. Stops early
// (fewer centres) once every pixel is already exactly on a centre.
std::vector<Point> chooseInitialCentres(const std::vector<Point>& points, int k, std::mt19937& rng) {
    std::vector<Point> centres;
    centres.push_back(points[rng() % points.size()]);

    std::vector<double> nearest(points.size());
    for (std::size_t i = 0; i < points.size(); ++i) {
        nearest[i] = squaredDistance(points[i], centres[0]);
    }

    while (static_cast<int>(centres.size()) < k) {
        double total = 0.0;
        for (double d : nearest) {
            total += d;
        }
        if (total <= 0.0) {
            break;  // every pixel already sits on a centre
        }

        const double target = nextUnit(rng) * total;
        double running = 0.0;
        std::size_t chosen = points.size() - 1;
        for (std::size_t i = 0; i < points.size(); ++i) {
            running += nearest[i];
            if (running > target && nearest[i] > 0.0) {
                chosen = i;
                break;
            }
        }
        // Guard: if rounding landed us on an already-covered pixel, walk
        // back to the nearest pixel that actually has distance > 0.
        while (nearest[chosen] <= 0.0 && chosen > 0) {
            --chosen;
        }

        centres.push_back(points[chosen]);
        for (std::size_t i = 0; i < points.size(); ++i) {
            nearest[i] = std::min(nearest[i], squaredDistance(points[i], centres.back()));
        }
    }
    return centres;
}

} // namespace

PaletteResult extractPalette(const std::vector<Rgb>& pixels, const PaletteOptions& options) {
    PaletteResult result;
    if (pixels.empty() || options.clusterCount <= 0) {
        result.converged = true;
        return result;
    }

    std::vector<Point> points;
    points.reserve(pixels.size());
    for (const Rgb& pixel : pixels) {
        points.push_back(toPoint(pixel));
    }

    std::mt19937 rng(options.seed);
    std::vector<Point> centres = chooseInitialCentres(points, options.clusterCount, rng);

    std::vector<std::size_t> assignment(points.size(), 0);
    std::vector<std::size_t> counts(centres.size(), 0);

    for (int iteration = 1; iteration <= options.maxIterations; ++iteration) {
        result.iterations = iteration;

        // Assign each pixel to its nearest centre.
        std::fill(counts.begin(), counts.end(), 0);
        std::vector<Point> sums(centres.size(), Point{0.0, 0.0, 0.0});
        for (std::size_t i = 0; i < points.size(); ++i) {
            const std::size_t c = nearestCentre(points[i], centres);
            assignment[i] = c;
            ++counts[c];
            for (int axis = 0; axis < 3; ++axis) {
                sums[c][static_cast<std::size_t>(axis)] += points[i][static_cast<std::size_t>(axis)];
            }
        }

        // Move each centre to the average of its pixels. A centre that lost
        // all its pixels is re-seeded on the pixel farthest from its own
        // centre, which is the most "unrepresented" colour.
        double largestShift = 0.0;
        for (std::size_t c = 0; c < centres.size(); ++c) {
            Point updated = centres[c];
            if (counts[c] > 0) {
                for (std::size_t axis = 0; axis < 3; ++axis) {
                    updated[axis] = sums[c][axis] / static_cast<double>(counts[c]);
                }
            } else {
                double worst = -1.0;
                for (std::size_t i = 0; i < points.size(); ++i) {
                    const double d = squaredDistance(points[i], centres[assignment[i]]);
                    if (d > worst) {
                        worst = d;
                        updated = points[i];
                    }
                }
            }
            largestShift = std::max(largestShift, std::sqrt(squaredDistance(updated, centres[c])));
            centres[c] = updated;
        }

        if (largestShift <= options.convergenceDistance) {
            result.converged = true;
            break;
        }
    }

    // Final tally against the final centres.
    std::fill(counts.begin(), counts.end(), 0);
    for (const Point& p : points) {
        ++counts[nearestCentre(p, centres)];
    }

    for (std::size_t c = 0; c < centres.size(); ++c) {
        if (counts[c] == 0) {
            continue;
        }
        Swatch swatch;
        swatch.colour = Rgb{toByte(centres[c][0]), toByte(centres[c][1]), toByte(centres[c][2])};
        swatch.share = static_cast<double>(counts[c]) / static_cast<double>(points.size());
        result.swatches.push_back(swatch);
    }

    std::stable_sort(result.swatches.begin(), result.swatches.end(),
                     [](const Swatch& a, const Swatch& b) { return a.share > b.share; });
    return result;
}

std::vector<Rgb> samplePixelsRgba(const std::uint8_t* rgba, int width, int height,
                                  std::size_t maxSamples) {
    std::vector<Rgb> samples;
    if (rgba == nullptr || width <= 0 || height <= 0 || maxSamples == 0) {
        return samples;
    }

    const std::size_t total = static_cast<std::size_t>(width) * static_cast<std::size_t>(height);
    const std::size_t step = std::max<std::size_t>(1, total / maxSamples);
    samples.reserve(std::min(total, maxSamples));

    for (std::size_t i = 0; i < total && samples.size() < maxSamples; i += step) {
        const std::uint8_t* pixel = rgba + i * 4;
        if (pixel[3] == 0) {
            continue;  // fully transparent - not part of the picture
        }
        samples.push_back(Rgb{pixel[0], pixel[1], pixel[2]});
    }
    return samples;
}

} // namespace lyric::visual
