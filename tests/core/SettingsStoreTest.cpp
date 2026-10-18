#include "Lyric/core/SettingsStore.hpp"
#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <string>

using lyric::core::SettingsStore;

namespace {
std::string tempFile(const std::string& name) {
    const auto path = std::filesystem::temp_directory_path() / name;
    std::filesystem::remove(path);
    return path.string();
}
} // namespace

TEST(SettingsStoreTest, MissingFileGivesDefaults) {
    SettingsStore store(tempFile("lyric_settings_missing.ini"));
    EXPECT_TRUE(store.load());
    EXPECT_EQ(store.getInt("a", 7), 7);
    EXPECT_EQ(store.getString("b", "x"), "x");
    EXPECT_TRUE(store.getBool("c", true));
    EXPECT_DOUBLE_EQ(store.getDouble("d", 1.5), 1.5);
}

TEST(SettingsStoreTest, ValuesRoundTripThroughTheFile) {
    const std::string path = tempFile("lyric_settings_roundtrip.ini");
    {
        SettingsStore store(path);
        store.setInt("idle.timeout", 45);
        store.setDouble("crossfade.seconds", 3.25);
        store.setBool("eq.enabled", true);
        store.setString("profile.name", "Booker Ñ 音");
        ASSERT_TRUE(store.save());
    }
    SettingsStore again(path);
    ASSERT_TRUE(again.load());
    EXPECT_EQ(again.getInt("idle.timeout"), 45);
    EXPECT_DOUBLE_EQ(again.getDouble("crossfade.seconds"), 3.25);
    EXPECT_TRUE(again.getBool("eq.enabled"));
    EXPECT_EQ(again.getString("profile.name"), "Booker Ñ 音");
}

TEST(SettingsStoreTest, NewlinesAndBackslashesInValuesSurvive) {
    const std::string path = tempFile("lyric_settings_escape.ini");
    SettingsStore store(path);
    store.setString("path", "C:\\Users\\Booker\nsecond line=with equals");
    ASSERT_TRUE(store.save());
    SettingsStore again(path);
    again.load();
    EXPECT_EQ(again.getString("path"), "C:\\Users\\Booker\nsecond line=with equals");
}

TEST(SettingsStoreTest, MalformedLinesAreSkippedAndWrongTypesFallBack) {
    const std::string path = tempFile("lyric_settings_bad.ini");
    {
        std::ofstream out(path, std::ios::binary);
        out << "# comment\n\nnot a setting\n=novalue\nidle=abc\ngood=12\nflag=maybe\nratio=1.5x\n";
    }
    SettingsStore store(path);
    ASSERT_TRUE(store.load());
    EXPECT_EQ(store.getInt("idle", 20), 20);
    EXPECT_EQ(store.getInt("good", 0), 12);
    EXPECT_TRUE(store.getBool("flag", true));
    EXPECT_DOUBLE_EQ(store.getDouble("ratio", 2.0), 2.0);
}

TEST(SettingsStoreTest, ABomAndWindowsLineEndingsAreAccepted) {
    const std::string path = tempFile("lyric_settings_bom.ini");
    {
        std::ofstream out(path, std::ios::binary);
        out << "\xEF\xBB\xBF" << "a=1\r\nb=two\r\n";
    }
    SettingsStore store(path);
    store.load();
    EXPECT_EQ(store.getInt("a"), 1);
    EXPECT_EQ(store.getString("b"), "two");
}

TEST(SettingsStoreTest, SavingNeverLeavesATemporaryFileBehind) {
    const std::string path = tempFile("lyric_settings_atomic.ini");
    SettingsStore store(path);
    store.setInt("a", 1);
    ASSERT_TRUE(store.save());
    store.setInt("a", 2);
    ASSERT_TRUE(store.save());
    EXPECT_TRUE(std::filesystem::exists(path));
    EXPECT_FALSE(std::filesystem::exists(path + ".tmp"));
}

TEST(SettingsStoreTest, DirtyTracksUnsavedChanges) {
    SettingsStore store(tempFile("lyric_settings_dirty.ini"));
    EXPECT_FALSE(store.dirty());
    store.setInt("a", 1);
    EXPECT_TRUE(store.dirty());
    store.save();
    EXPECT_FALSE(store.dirty());
    store.setInt("a", 1);  // same value: nothing to save
    EXPECT_FALSE(store.dirty());
    store.remove("a");
    EXPECT_TRUE(store.dirty());
    EXPECT_FALSE(store.contains("a"));
}

TEST(SettingsStoreTest, InMemoryStoreNeverTouchesTheDisk) {
    SettingsStore store;
    store.setInt("a", 1);
    EXPECT_TRUE(store.save());
    EXPECT_EQ(store.getInt("a"), 1);
}

TEST(SettingsStoreTest, UnknownKeysAreKeptWhenSavingAgain) {
    const std::string path = tempFile("lyric_settings_unknown.ini");
    {
        std::ofstream out(path);
        out << "future.setting=keep me\n";
    }
    SettingsStore store(path);
    store.load();
    store.setInt("new", 3);
    store.save();
    SettingsStore again(path);
    again.load();
    EXPECT_EQ(again.getString("future.setting"), "keep me");
}
