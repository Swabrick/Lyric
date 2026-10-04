#include "Lyric/core/TrackIdentity.hpp"
#include <gtest/gtest.h>

#include <cstdio>
#include <filesystem>
#include <fstream>

using lyric::core::computeTrackIdentity;

namespace {

// Creates a small temp file with the given content and returns its path.
// Cleaned up by each test itself - no fixture needed for just a few cases.
std::string writeTempFile(const std::string& name, const std::string& content) {
    const std::string path = (std::filesystem::temp_directory_path() / name).string();
    std::ofstream file(path, std::ios::binary);
    file << content;
    file.close();
    return path;
}

} // namespace

TEST(TrackIdentityTest, ReturnsNulloptForMissingFile) {
    auto identity = computeTrackIdentity("C:\\this\\path\\definitely\\does\\not\\exist.mp3");
    EXPECT_FALSE(identity.has_value());
}

TEST(TrackIdentityTest, SameContentProducesSameHash) {
    const std::string pathA = writeTempFile("lyric_test_identity_a.bin", "identical content");
    const std::string pathB = writeTempFile("lyric_test_identity_b.bin", "identical content");

    auto identityA = computeTrackIdentity(pathA);
    auto identityB = computeTrackIdentity(pathB);

    ASSERT_TRUE(identityA.has_value());
    ASSERT_TRUE(identityB.has_value());
    EXPECT_EQ(identityA->contentHash, identityB->contentHash);
    EXPECT_EQ(identityA->fileSize, identityB->fileSize);

    std::remove(pathA.c_str());
    std::remove(pathB.c_str());
}

TEST(TrackIdentityTest, DifferentContentProducesDifferentHash) {
    const std::string pathA = writeTempFile("lyric_test_identity_c.bin", "content one");
    const std::string pathB = writeTempFile("lyric_test_identity_d.bin", "content two, longer");

    auto identityA = computeTrackIdentity(pathA);
    auto identityB = computeTrackIdentity(pathB);

    ASSERT_TRUE(identityA.has_value());
    ASSERT_TRUE(identityB.has_value());
    EXPECT_NE(identityA->contentHash, identityB->contentHash);

    std::remove(pathA.c_str());
    std::remove(pathB.c_str());
}

TEST(TrackIdentityTest, FileIdIsPopulatedOnWindows) {
    const std::string path = writeTempFile("lyric_test_identity_e.bin", "some content");
    auto identity = computeTrackIdentity(path);

    ASSERT_TRUE(identity.has_value());
#ifdef _WIN32
    EXPECT_NE(identity->fileId, 0u);
#endif

    std::remove(path.c_str());
}
