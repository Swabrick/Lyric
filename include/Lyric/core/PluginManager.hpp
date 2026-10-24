#pragma once

#include "Lyric/core/PluginLoader.hpp"

#include <cstdint>
#include <filesystem>
#include <memory>
#include <set>
#include <string>
#include <vector>

namespace lyric::core {

/// What the plugin manager knows about one library found in the plugin folder.
struct PluginInfo {
    std::string path;          ///< UTF-8 path of the library
    std::string fileName;
    bool loaded = false;       ///< true if it loaded and passed the host's checks
    std::string error;         ///< why it did not load (empty when loaded)
    std::string name;          ///< from the plugin's descriptor (empty if it did not load)
    std::string author;
    std::string version;
    std::uint32_t type = 0;
    std::string typeName;      ///< "Audio filter", "Visualizer", "Metadata scraper"
    bool enabled = true;       ///< the user's switch (only meaningful for loaded plugins)
    std::shared_ptr<LoadedPlugin> plugin;
};

/// Finds, loads and tracks the third-party plugins in one folder (Module
/// "plugin architecture"). Loading is defensive: a broken library never stops
/// the others and is reported with a reason. The user's enable/disable choices
/// are remembered by plugin NAME, so they survive renaming or updating the file.
class PluginManager {
public:
    /// True for a file that looks like a plugin library on this platform (.dll / .so / .dylib).
    static bool looksLikePlugin(const std::filesystem::path& file);

    /// Names the user has switched off (persist these and pass them back with setDisabledNames()).
    const std::set<std::string>& disabledNames() const { return disabled_; }
    void setDisabledNames(std::set<std::string> names);

    /// Loads every plugin library directly inside `folder` (not sub-folders).
    /// Replaces the previous list. Returns how many loaded successfully.
    std::size_t scan(const std::filesystem::path& folder);

    /// Loads one library (used by tests and "add plugin"). Returns false if it failed.
    bool addFile(const std::filesystem::path& file);

    const std::vector<PluginInfo>& plugins() const { return plugins_; }
    std::size_t loadedCount() const;

    /// Switches a loaded plugin on or off by name. Returns false if no loaded plugin has that name.
    bool setEnabled(const std::string& name, bool enabled);
    bool isEnabled(const std::string& name) const { return disabled_.count(name) == 0; }

    /// The loaded, enabled plugins of one type, in file-name order.
    std::vector<std::shared_ptr<LoadedPlugin>> enabledOfType(std::uint32_t type) const;

    static std::string typeNameFor(std::uint32_t type);

private:
    void applyDisabled();

    std::vector<PluginInfo> plugins_;
    std::set<std::string> disabled_;
};

} // namespace lyric::core
