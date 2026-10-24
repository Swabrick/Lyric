// The plugin manager: finding plugin libraries in a folder, reporting the ones
// that fail, and remembering the user's on/off choices by plugin name.

#include "Lyric/core/PluginManager.hpp"
#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>

using lyric::core::PluginManager;
namespace fs = std::filesystem;

namespace {

/// A fresh folder holding a copy of the good test plugin, the one that lies
/// about its API version, and a file that merely has the right extension.
fs::path makeFolder(const std::string& name, bool includeGarbage = true, bool includeBadVersion = true) {
    const fs::path dir = fs::temp_directory_path() / name;
    fs::remove_all(dir);
    fs::create_directories(dir);
    const fs::path good = LYRIC_TEST_PLUGIN_PATH;
    fs::copy_file(good, dir / ("a_good" + good.extension().string()));
    if (includeBadVersion) {
        const fs::path bad = LYRIC_TEST_PLUGIN_BAD_VERSION_PATH;
        fs::copy_file(bad, dir / ("b_badversion" + bad.extension().string()));
    }
    if (includeGarbage) {
        std::ofstream(dir / ("c_garbage" + good.extension().string())) << "this is not a library";
    }
    std::ofstream(dir / "readme.txt") << "ignored";
    fs::create_directories(dir / "subfolder");
    return dir;
}

} // namespace

TEST(PluginManagerTest, RecognisesLibraryFileNames) {
#if defined(_WIN32)
    EXPECT_TRUE(PluginManager::looksLikePlugin("x/Filter.DLL"));
    EXPECT_FALSE(PluginManager::looksLikePlugin("x/filter.so"));
#else
    EXPECT_TRUE(PluginManager::looksLikePlugin("x/filter.so"));
    EXPECT_FALSE(PluginManager::looksLikePlugin("x/filter.dll"));
#endif
    EXPECT_FALSE(PluginManager::looksLikePlugin("x/readme.txt"));
    EXPECT_FALSE(PluginManager::looksLikePlugin("x/noextension"));
}

TEST(PluginManagerTest, ScanLoadsTheGoodOnesAndReportsTheBrokenOnes) {
    const fs::path dir = makeFolder("lyric_pm_scan");
    PluginManager manager;
    EXPECT_EQ(manager.scan(dir), 1u);
    ASSERT_EQ(manager.plugins().size(), 3u) << "readme.txt and the sub-folder are not plugins";
    const auto& good = manager.plugins()[0];
    EXPECT_TRUE(good.loaded);
    EXPECT_FALSE(good.name.empty());
    EXPECT_EQ(good.type, LYRIC_PLUGIN_TYPE_AUDIO_FILTER);
    EXPECT_EQ(good.typeName, "Audio filter");
    EXPECT_TRUE(good.error.empty());
    EXPECT_TRUE(good.enabled);
    EXPECT_FALSE(manager.plugins()[1].loaded);
    EXPECT_FALSE(manager.plugins()[1].error.empty()) << "the version mismatch is explained";
    EXPECT_FALSE(manager.plugins()[2].loaded);
    EXPECT_FALSE(manager.plugins()[2].error.empty());
    EXPECT_TRUE(manager.plugins()[2].name.empty());
}

TEST(PluginManagerTest, AMissingFolderGivesAnEmptyList) {
    PluginManager manager;
    EXPECT_EQ(manager.scan("/definitely/not/a/folder"), 0u);
    EXPECT_TRUE(manager.plugins().empty());
}

TEST(PluginManagerTest, FilesAreListedInNameOrder) {
    const fs::path dir = makeFolder("lyric_pm_order");
    PluginManager manager;
    manager.scan(dir);
    ASSERT_EQ(manager.plugins().size(), 3u);
    EXPECT_LT(manager.plugins()[0].fileName, manager.plugins()[1].fileName);
    EXPECT_LT(manager.plugins()[1].fileName, manager.plugins()[2].fileName);
}

TEST(PluginManagerTest, SwitchingAPluginOffRemovesItFromTheEnabledList) {
    const fs::path dir = makeFolder("lyric_pm_toggle", false, false);
    PluginManager manager;
    manager.scan(dir);
    const std::string name = manager.plugins()[0].name;
    EXPECT_EQ(manager.enabledOfType(LYRIC_PLUGIN_TYPE_AUDIO_FILTER).size(), 1u);
    EXPECT_TRUE(manager.setEnabled(name, false));
    EXPECT_FALSE(manager.plugins()[0].enabled);
    EXPECT_TRUE(manager.enabledOfType(LYRIC_PLUGIN_TYPE_AUDIO_FILTER).empty());
    EXPECT_TRUE(manager.setEnabled(name, true));
    EXPECT_EQ(manager.enabledOfType(LYRIC_PLUGIN_TYPE_AUDIO_FILTER).size(), 1u);
    EXPECT_TRUE(manager.enabledOfType(LYRIC_PLUGIN_TYPE_VISUALIZER).empty());
}

TEST(PluginManagerTest, UnknownNamesCannotBeToggled) {
    const fs::path dir = makeFolder("lyric_pm_unknown", false, false);
    PluginManager manager;
    manager.scan(dir);
    EXPECT_FALSE(manager.setEnabled("No Such Plugin", false));
    EXPECT_TRUE(manager.disabledNames().empty());
}

TEST(PluginManagerTest, TheOffSwitchSurvivesARescanBecauseItIsKeptByName) {
    const fs::path dir = makeFolder("lyric_pm_persist", false, false);
    std::set<std::string> remembered;
    {
        PluginManager first;
        first.scan(dir);
        first.setEnabled(first.plugins()[0].name, false);
        remembered = first.disabledNames();
    }
    ASSERT_EQ(remembered.size(), 1u);
    PluginManager second;
    second.setDisabledNames(remembered);
    second.scan(dir);
    EXPECT_FALSE(second.plugins()[0].enabled);
    EXPECT_TRUE(second.enabledOfType(LYRIC_PLUGIN_TYPE_AUDIO_FILTER).empty());
}

TEST(PluginManagerTest, TypeNamesAreReadable) {
    EXPECT_EQ(PluginManager::typeNameFor(LYRIC_PLUGIN_TYPE_VISUALIZER), "Visualizer");
    EXPECT_EQ(PluginManager::typeNameFor(LYRIC_PLUGIN_TYPE_METADATA_SCRAPER), "Metadata scraper");
    EXPECT_EQ(PluginManager::typeNameFor(99), "Unknown");
}
