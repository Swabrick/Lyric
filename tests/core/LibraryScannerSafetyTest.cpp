// A scan that could not look at everything must never make the library forget songs.

#include "Lyric/core/LibraryDatabase.hpp"
#include "Lyric/core/LibraryScanner.hpp"
#include "Lyric/core/PathUtil.hpp"
#include "support/TaggedWav.hpp"
#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>

using namespace lyric::core;
namespace fs = std::filesystem;

namespace {
struct TempDir {
    fs::path dir;
    explicit TempDir(const std::string& name) : dir(fs::temp_directory_path() / name) {
        fs::remove_all(dir);
        fs::create_directories(dir);
    }
    ~TempDir() { fs::remove_all(dir); }
};
}  // namespace

TEST(LibraryScannerSafetyTest, AFolderThatIsNotThereKeepsItsSongs) {
    // A music drive that is unplugged, or a folder that was renamed: the folder cannot be read at all.
    TempDir tmp("lyric_scan_safety_root");
    lyric::testing::writeTaggedWav(tmp.dir / "a.wav", {.title = "A", .artist = "X", .album = "Y"});
    lyric::testing::writeTaggedWav(tmp.dir / "b.wav", {.title = "B", .artist = "X", .album = "Y"});
    LibraryDatabase db(":memory:");
    ASSERT_EQ(scanFolder(db, pathToUtf8(tmp.dir)).added, 2);

    const std::string folder = pathToUtf8(tmp.dir);
    fs::rename(tmp.dir, tmp.dir.string() + "_moved");
    const ScanResult result = scanFolder(db, folder);
    EXPECT_FALSE(result.complete) << "the scan says it could not look at everything";
    EXPECT_EQ(result.removed, 0);
    EXPECT_EQ(db.trackCount(), 2) << "an unplugged drive must not empty the library";
    fs::rename(tmp.dir.string() + "_moved", tmp.dir);
}

TEST(LibraryScannerSafetyTest, AFileThatCannotBeReadRightNowKeepsItsOldRecord) {
    TempDir tmp("lyric_scan_safety_unreadable");
    const std::string keep = lyric::testing::writeTaggedWav(tmp.dir / "keep.wav", {.title = "Keep", .artist = "X", .album = "Y"});
    const std::string flaky = lyric::testing::writeTaggedWav(tmp.dir / "flaky.wav", {.title = "Flaky", .artist = "X", .album = "Y"});
    LibraryDatabase db(":memory:");
    ASSERT_EQ(scanFolder(db, pathToUtf8(tmp.dir)).added, 2);

    // The file is being rewritten (a download, a tag editor): for a moment it is not a readable song.
    { std::ofstream out(pathFromUtf8(flaky), std::ios::binary | std::ios::trunc); out << "not audio yet, still being written"; }
    const ScanResult result = scanFolder(db, pathToUtf8(tmp.dir));
    EXPECT_EQ(result.failed, 1);
    EXPECT_EQ(result.removed, 0) << "the file is still there, so its record stays";
    EXPECT_EQ(db.trackCount(), 2);
    EXPECT_TRUE(result.complete) << "the folder itself was read completely";
    (void)keep;
}

TEST(LibraryScannerSafetyTest, ASongThatReallyWasDeletedIsStillForgotten) {
    TempDir tmp("lyric_scan_safety_deleted");
    const std::string a = lyric::testing::writeTaggedWav(tmp.dir / "a.wav", {.title = "A", .artist = "X", .album = "Y"});
    lyric::testing::writeTaggedWav(tmp.dir / "b.wav", {.title = "B", .artist = "X", .album = "Y"});
    LibraryDatabase db(":memory:");
    ASSERT_EQ(scanFolder(db, pathToUtf8(tmp.dir)).added, 2);
    fs::remove(pathFromUtf8(a));
    const ScanResult result = scanFolder(db, pathToUtf8(tmp.dir));
    EXPECT_TRUE(result.complete);
    EXPECT_EQ(result.removed, 1);
    EXPECT_EQ(db.trackCount(), 1);
}

TEST(LibraryScannerSafetyTest, ACancelledScanForgetsNothing) {
    TempDir tmp("lyric_scan_safety_cancel");
    for (int i = 0; i < 4; ++i) lyric::testing::writeTaggedWav(tmp.dir / ("t" + std::to_string(i) + ".wav"), {.title = "T", .artist = "X", .album = "Y"});
    LibraryDatabase db(":memory:");
    ASSERT_EQ(scanFolder(db, pathToUtf8(tmp.dir)).added, 4);
    std::atomic<bool> cancel{true};
    const ScanResult result = scanFolder(db, pathToUtf8(tmp.dir), nullptr, &cancel);
    EXPECT_TRUE(result.cancelled);
    EXPECT_EQ(db.trackCount(), 4);
}
