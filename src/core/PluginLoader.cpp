#include "Lyric/core/PluginLoader.hpp"
#include "Lyric/core/PathUtil.hpp"

#if defined(_WIN32)
#  define WIN32_LEAN_AND_MEAN
#  include <windows.h>
#else
#  include <dlfcn.h>
#endif

namespace lyric::core {

// Owns the operating system's handle to the loaded library.
struct LoadedPlugin::Handle {
#if defined(_WIN32)
    HMODULE module = nullptr;
    ~Handle() {
        if (module != nullptr) {
            FreeLibrary(module);
        }
    }
#else
    void* module = nullptr;
    ~Handle() {
        if (module != nullptr) {
            dlclose(module);
        }
    }
#endif
};

LoadedPlugin::~LoadedPlugin() = default;

std::string LoadedPlugin::name() const {
    return descriptor_->name != nullptr ? descriptor_->name : "(unnamed plugin)";
}

namespace {

PluginLoadResult fail(std::string message) {
    PluginLoadResult result;
    result.error = std::move(message);
    return result;
}

// Checks that the descriptor is complete for its declared type, so the
// host never calls a null function pointer later.
std::string validate(const LyricPluginDescriptor& d) {
    if (d.struct_size < sizeof(LyricPluginDescriptor)) {
        return "descriptor is too small (plugin built against an older header?)";
    }
    if (d.api_version != LYRIC_PLUGIN_API_VERSION) {
        return "plugin API version " + std::to_string(d.api_version) +
               " does not match this host's version " + std::to_string(LYRIC_PLUGIN_API_VERSION);
    }
    switch (d.type) {
        case LYRIC_PLUGIN_TYPE_AUDIO_FILTER:
            if (d.audio_filter == nullptr || d.audio_filter->create == nullptr ||
                d.audio_filter->process == nullptr || d.audio_filter->destroy == nullptr) {
                return "audio filter plugin is missing create/process/destroy";
            }
            return {};
        case LYRIC_PLUGIN_TYPE_VISUALIZER:
            if (d.visualizer == nullptr || d.visualizer->create == nullptr ||
                d.visualizer->render == nullptr || d.visualizer->destroy == nullptr) {
                return "visualizer plugin is missing create/render/destroy";
            }
            return {};
        case LYRIC_PLUGIN_TYPE_METADATA_SCRAPER:
            if (d.metadata_scraper == nullptr || d.metadata_scraper->lookup == nullptr) {
                return "metadata scraper plugin is missing lookup";
            }
            return {};
        default:
            return "unknown plugin type " + std::to_string(d.type);
    }
}

} // namespace

PluginLoadResult loadPlugin(const std::filesystem::path& path) {
    if (!std::filesystem::exists(path)) {
        return fail("plugin file not found: " + lyric::core::pathToUtf8(path));
    }

    auto handle = std::make_unique<LoadedPlugin::Handle>();
    void* entry = nullptr;

#if defined(_WIN32)
    handle->module = LoadLibraryW(path.c_str());
    if (handle->module == nullptr) {
        return fail("could not load '" + lyric::core::pathToUtf8(path) + "' (Windows error " +
                    std::to_string(GetLastError()) + ")");
    }
    entry = reinterpret_cast<void*>(GetProcAddress(handle->module, LYRIC_PLUGIN_ENTRY_POINT));
#else
    handle->module = dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
    if (handle->module == nullptr) {
        const char* reason = dlerror();
        return fail("could not load '" + lyric::core::pathToUtf8(path) + "': " + (reason ? reason : "unknown error"));
    }
    entry = dlsym(handle->module, LYRIC_PLUGIN_ENTRY_POINT);
#endif

    if (entry == nullptr) {
        return fail("'" + lyric::core::pathToUtf8(path) + "' is not a Lyric plugin (no " +
                    std::string(LYRIC_PLUGIN_ENTRY_POINT) + " export)");
    }

    const auto getDescriptor = reinterpret_cast<LyricPluginGetDescriptorFn>(entry);
    const LyricPluginDescriptor* descriptor = getDescriptor();
    if (descriptor == nullptr) {
        return fail("plugin returned no descriptor");
    }

    if (std::string problem = validate(*descriptor); !problem.empty()) {
        return fail(std::move(problem));
    }

    // LoadedPlugin's constructor is private, so make_shared can't be used.
    std::shared_ptr<LoadedPlugin> plugin(new LoadedPlugin());
    plugin->handle_ = std::move(handle);
    plugin->descriptor_ = descriptor;

    PluginLoadResult result;
    result.plugin = std::move(plugin);
    return result;
}

// ------------------------------------------------------------- Audio filter

std::unique_ptr<PluginAudioFilter> PluginAudioFilter::create(std::shared_ptr<LoadedPlugin> plugin,
                                                             int sampleRate, int channelCount) {
    if (!plugin || plugin->type() != LYRIC_PLUGIN_TYPE_AUDIO_FILTER) {
        return nullptr;
    }
    void* instance = plugin->descriptor().audio_filter->create(sampleRate, channelCount);
    if (instance == nullptr) {
        return nullptr;
    }
    return std::unique_ptr<PluginAudioFilter>(
        new PluginAudioFilter(std::move(plugin), instance, channelCount));
}

PluginAudioFilter::PluginAudioFilter(std::shared_ptr<LoadedPlugin> plugin, void* instance,
                                     int channelCount)
    : plugin_(std::move(plugin)), instance_(instance), channelCount_(channelCount) {}

PluginAudioFilter::~PluginAudioFilter() {
    plugin_->descriptor().audio_filter->destroy(instance_);
}

void PluginAudioFilter::process(float* interleaved, std::size_t frameCount) {
    plugin_->descriptor().audio_filter->process(instance_, interleaved,
                                                static_cast<std::int32_t>(frameCount));
}

} // namespace lyric::core
