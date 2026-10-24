#pragma once

#include "Lyric/plugin/lyric_plugin.h"

#include <cstddef>
#include <filesystem>
#include <memory>
#include <string>

namespace lyric::core {

struct PluginLoadResult;

/// A plugin library that has been loaded and validated. Unloads the
/// library when the last owner releases it.
///
/// Always held through std::shared_ptr (see loadPlugin): every object
/// created from the plugin keeps a copy, so the library can never be
/// unloaded while its code is still in use.
class LoadedPlugin {
public:
    ~LoadedPlugin();
    LoadedPlugin(const LoadedPlugin&) = delete;
    LoadedPlugin& operator=(const LoadedPlugin&) = delete;

    /// The validated descriptor. Valid as long as this object lives.
    const LyricPluginDescriptor& descriptor() const { return *descriptor_; }

    std::string name() const;
    std::uint32_t type() const { return descriptor_->type; }

private:
    friend PluginLoadResult loadPlugin(const std::filesystem::path&);
    LoadedPlugin() = default;

    struct Handle;
    std::unique_ptr<Handle> handle_;
    const LyricPluginDescriptor* descriptor_ = nullptr;
};

struct PluginLoadResult {
    std::shared_ptr<LoadedPlugin> plugin;  ///< null on failure
    std::string error;                     ///< why it failed, for the user/log

    explicit operator bool() const { return plugin != nullptr; }
};

/// Loads the shared library at `path`, finds its entry point and checks
/// that it speaks this host's API version and is internally consistent.
/// Never throws; problems are reported through PluginLoadResult::error.
PluginLoadResult loadPlugin(const std::filesystem::path& path);

/// One running instance of an audio-filter plugin, owned with RAII:
/// destroying this object calls the plugin's destroy().
class PluginAudioFilter {
public:
    /// Returns nullptr if `plugin` isn't an audio filter or its create()
    /// fails.
    static std::unique_ptr<PluginAudioFilter> create(std::shared_ptr<LoadedPlugin> plugin,
                                                     int sampleRate, int channelCount);
    ~PluginAudioFilter();

    PluginAudioFilter(const PluginAudioFilter&) = delete;
    PluginAudioFilter& operator=(const PluginAudioFilter&) = delete;

    /// Processes interleaved samples in place.
    void process(float* interleaved, std::size_t frameCount);

private:
    PluginAudioFilter(std::shared_ptr<LoadedPlugin> plugin, void* instance, int channelCount);

    std::shared_ptr<LoadedPlugin> plugin_;  // keeps the library loaded
    void* instance_;
    [[maybe_unused]] int channelCount_;  // kept for filters that need the layout later
};

} // namespace lyric::core
