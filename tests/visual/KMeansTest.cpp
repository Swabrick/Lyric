#include "Lyric/visual/KMeans.hpp"
#include <gtest/gtest.h>

#include <chrono>
#include <cmath>
#include <cstdint>
#include <vector>

using lyric::visual::extractPalette;
using lyric::visual::PaletteOptions;
using lyric::visual::PaletteResult;
using lyric::visual::Rgb;
using lyric::visual::samplePixelsRgba;

namespace {

// Tiny deterministic noise source so tests never depend on a real RNG.
struct Lcg {
    std::uint32_t state = 1;
    int next(int range) {  // returns -range..+range
        state = state * 1664525u + 1013904223u;
        return static_cast<int>((state >> 16) % static_cast<std::uint32_t>(2 * range + 1)) - range;
    }
};

std::uint8_t clampByte(int v) {
    return static_cast<std::uint8_t>(v < 0 ? 0 : (v > 255 ? 255 : v));
}

void addCluster(std::vector<Rgb>& out, Rgb centre, int count, Lcg& rng, int noise = 6) {
    for (int i = 0; i < count; ++i) {
        out.push_back(Rgb{clampByte(centre.r + rng.next(noise)), clampByte(centre.g + rng.next(noise)),
                          clampByte(centre.b + rng.next(noise))});
    }
}

double distance(Rgb a, Rgb b) {
    const double dr = static_cast<double>(a.r) - b.r;
    const double dg = static_cast<double>(a.g) - b.g;
    const double db = static_cast<double>(a.b) - b.b;
    return std::sqrt(dr * dr + dg * dg + db * db);
}

// Four clearly separated colours with shares 40 / 30 / 20 / 10 %.
std::vector<Rgb> makeFourColourImage(int total = 1000) {
    Lcg rng;
    std::vector<Rgb> pixels;
    addCluster(pixels, {220, 30, 30}, total * 40 / 100, rng);    // red
    addCluster(pixels, {30, 200, 60}, total * 30 / 100, rng);    // green
    addCluster(pixels, {40, 60, 230}, total * 20 / 100, rng);    // blue
    addCluster(pixels, {240, 220, 40}, total * 10 / 100, rng);   // yellow
    return pixels;
}

bool nearAnySwatch(const PaletteResult& result, Rgb target, double tolerance) {
    for (const auto& swatch : result.swatches) {
        if (distance(swatch.colour, target) <= tolerance) {
            return true;
        }
    }
    return false;
}

} // namespace

TEST(KMeansTest, RecoversFourSeparatedColoursWithTheirShares) {
    const auto result = extractPalette(makeFourColourImage());

    ASSERT_EQ(result.swatches.size(), 4u);
    EXPECT_TRUE(nearAnySwatch(result, {220, 30, 30}, 8.0));
    EXPECT_TRUE(nearAnySwatch(result, {30, 200, 60}, 8.0));
    EXPECT_TRUE(nearAnySwatch(result, {40, 60, 230}, 8.0));
    EXPECT_TRUE(nearAnySwatch(result, {240, 220, 40}, 8.0));

    // Sorted largest first, with the right proportions.
    EXPECT_NEAR(result.swatches[0].share, 0.40, 0.01);
    EXPECT_NEAR(result.swatches[1].share, 0.30, 0.01);
    EXPECT_NEAR(result.swatches[2].share, 0.20, 0.01);
    EXPECT_NEAR(result.swatches[3].share, 0.10, 0.01);
    EXPECT_LT(distance(result.swatches[0].colour, Rgb{220, 30, 30}), 8.0);
}

TEST(KMeansTest, ConvergesWellBeforeTheIterationCap) {
    const auto result = extractPalette(makeFourColourImage(5000));
    EXPECT_TRUE(result.converged);
    EXPECT_GE(result.iterations, 1);
    EXPECT_LT(result.iterations, 15);
}

TEST(KMeansTest, TenThousandPixelsAreClusteredQuickly) {
    const auto pixels = makeFourColourImage(10000);
    const auto start = std::chrono::steady_clock::now();
    const auto result = extractPalette(pixels);
    const auto elapsed = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start);

    EXPECT_EQ(result.swatches.size(), 4u);
    EXPECT_LT(elapsed.count(), 500.0);  // generous: debug builds are slow
}

TEST(KMeansTest, SameSeedGivesTheSamePalette) {
    const auto pixels = makeFourColourImage();
    const auto a = extractPalette(pixels);
    const auto b = extractPalette(pixels);
    ASSERT_EQ(a.swatches.size(), b.swatches.size());
    for (std::size_t i = 0; i < a.swatches.size(); ++i) {
        EXPECT_EQ(a.swatches[i].colour, b.swatches[i].colour);
        EXPECT_DOUBLE_EQ(a.swatches[i].share, b.swatches[i].share);
    }
}

TEST(KMeansTest, SingleColourImageGivesOneFullSwatch) {
    const std::vector<Rgb> pixels(500, Rgb{10, 20, 30});
    const auto result = extractPalette(pixels);
    ASSERT_EQ(result.swatches.size(), 1u);
    EXPECT_EQ(result.swatches[0].colour, (Rgb{10, 20, 30}));
    EXPECT_DOUBLE_EQ(result.swatches[0].share, 1.0);
}

TEST(KMeansTest, FewerDistinctColoursThanClustersGivesFewerSwatches) {
    std::vector<Rgb> pixels(300, Rgb{255, 0, 0});
    pixels.insert(pixels.end(), 100, Rgb{0, 0, 255});
    const auto result = extractPalette(pixels);
    ASSERT_EQ(result.swatches.size(), 2u);
    EXPECT_NEAR(result.swatches[0].share, 0.75, 1e-9);
    EXPECT_NEAR(result.swatches[1].share, 0.25, 1e-9);
}

TEST(KMeansTest, FewerPixelsThanClustersIsHandled) {
    const std::vector<Rgb> pixels = {{255, 0, 0}, {0, 255, 0}};
    const auto result = extractPalette(pixels);
    EXPECT_EQ(result.swatches.size(), 2u);
}

TEST(KMeansTest, EmptyInputGivesEmptyPalette) {
    const auto result = extractPalette({});
    EXPECT_TRUE(result.swatches.empty());
}

TEST(KMeansTest, SharesAlwaysSumToOne) {
    PaletteOptions options;
    options.clusterCount = 3;
    const auto result = extractPalette(makeFourColourImage(), options);
    double total = 0.0;
    for (const auto& swatch : result.swatches) {
        total += swatch.share;
    }
    EXPECT_NEAR(total, 1.0, 1e-9);
    EXPECT_LE(result.swatches.size(), 3u);
}

TEST(KMeansTest, SamplingSkipsTransparentPixelsAndRespectsTheLimit) {
    // 4x2 image: left half opaque red, right half fully transparent.
    std::vector<std::uint8_t> rgba;
    for (int y = 0; y < 2; ++y) {
        for (int x = 0; x < 4; ++x) {
            const bool opaque = x < 2;
            rgba.insert(rgba.end(), {255, 0, 0, static_cast<std::uint8_t>(opaque ? 255 : 0)});
        }
    }
    const auto all = samplePixelsRgba(rgba.data(), 4, 2, 100);
    EXPECT_EQ(all.size(), 4u);
    EXPECT_EQ(all[0], (Rgb{255, 0, 0}));

    std::vector<std::uint8_t> big(100 * 100 * 4, 255);
    const auto limited = samplePixelsRgba(big.data(), 100, 100, 1000);
    EXPECT_LE(limited.size(), 1000u);
    EXPECT_GE(limited.size(), 900u);  // spread across the whole image

    EXPECT_TRUE(samplePixelsRgba(nullptr, 10, 10).empty());
}
