#include "Lyric/core/PluginManager.hpp"

#include "Lyric/core/PathUtil.hpp"

#include <algorithm>
#include <cctype>
#include <system_error>

namespace lyric::core {

namespace {
std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}
}

bool PluginManager::looksLikePlugin(const std::filesystem::path& file) {
    const std::string ext = lower(pathToUtf8(file.extension()));
#if defined(_WIN32)
    return ext == ".dll";
#elif defined(__APPLE__)
    return ext == ".dylib" || ext == ".so";
#else
    return ext == ".so";
#endif
}

std::string PluginManager::typeNameFor(std::uint32_t type) {
    switch (type) {
        case LYRIC_PLUGIN_TYPE_AUDIO_FILTER: return "Audio filter";
        case LYRIC_PLUGIN_TYPE_VISUALIZER: return "Visualizer";
        case LYRIC_PLUGIN_TYPE_METADATA_SCRAPER: return "Metadata scraper";
        default: return "Unknown";
    }
}

void PluginManager::setDisabledNames(std::set<std::string> names) {
    disabled_ = std::move(names);
    applyDisabled();
}

void PluginManager::applyDisabled() {
    for (PluginInfo& p : plugins_) {
        p.enabled = !p.loaded || disabled_.count(p.name) == 0;
    }
}

bool PluginManager::addFile(const std::filesystem::path& file) {
    PluginInfo info;
    info.path = pathToUtf8(file);
    info.fileName = pathToUtf8(file.filename());
    PluginLoadResult result = loadPlugin(file);
    if (result) {
        const LyricPluginDescriptor& d = result.plugin->descriptor();
        info.loaded = true;
        info.name = d.name ? d.name : "";
        info.author = d.author ? d.author : "";
        info.version = d.version ? d.version : "";
        info.type = d.type;
        info.typeName = typeNameFor(d.type);
        info.plugin = std::move(result.plugin);
    } else {
        info.error = result.error;
    }
    info.enabled = !info.loaded || disabled_.count(info.name) == 0;
    const bool ok = info.loaded;
    plugins_.push_back(std::move(info));
    return ok;
}

std::size_t PluginManager::scan(const std::filesystem::path& folder) {
    plugins_.clear();
    std::error_code error;
    std::vector<std::filesystem::path> files;
    for (std::filesystem::directory_iterator it(folder, std::filesystem::directory_options::skip_permission_denied, error), end;
         !error && it != end; it.increment(error)) {
        std::error_code fileError;
        if (it->is_regular_file(fileError) && looksLikePlugin(it->path())) {
            files.push_back(it->path());
        }
    }
    std::sort(files.begin(), files.end(), [](const auto& a, const auto& b) { return lower(pathToUtf8(a.filename())) < lower(pathToUtf8(b.filename())); });
    for (const auto& file : files) {
        addFile(file);
    }
    return loadedCount();
}

std::size_t PluginManager::loadedCount() const {
    return static_cast<std::size_t>(std::count_if(plugins_.begin(), plugins_.end(), [](const PluginInfo& p) { return p.loaded; }));
}

bool PluginManager::setEnabled(const std::string& name, bool enabled) {
    bool found = false;
    for (PluginInfo& p : plugins_) {
        if (p.loaded && p.name == name) {
            found = true;
        }
    }
    if (!found) {
        return false;
    }
    if (enabled) {
        disabled_.erase(name);
    } else {
        disabled_.insert(name);
    }
    applyDisabled();
    return true;
}

std::vector<std::shared_ptr<LoadedPlugin>> PluginManager::enabledOfType(std::uint32_t type) const {
    std::vector<std::shared_ptr<LoadedPlugin>> out;
    for (const PluginInfo& p : plugins_) {
        if (p.loaded && p.enabled && p.type == type) {
            out.push_back(p.plugin);
        }
    }
    return out;
}

} // namespace lyric::core
