#pragma once

#include "Lyric/core/IInputStream.hpp"

#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace lyric::core {

/// Where the player's bytes come from, by URI scheme. This is the "Phase 2"
/// provision of the roadmap: the decoder asks the registry for an IInputStream
/// and never hardcodes std::ifstream. Local files are built in ("file://..."
/// or a plain path); HLS, HTTP, torrent... register their own scheme later
/// without touching the engine.
class InputStreamRegistry {
public:
    using Factory = std::function<std::unique_ptr<IInputStream>(const std::string& uri)>;

    /// A registry that already knows local files.
    InputStreamRegistry();

    /// Adds or replaces a scheme ("http", "magnet", ...). Schemes are case-insensitive.
    void registerScheme(const std::string& scheme, Factory factory);
    bool hasScheme(const std::string& scheme) const;
    /// The registered schemes, sorted ("file" is always among them).
    std::vector<std::string> schemes() const;

    /// Opens `uri`: a "scheme://..." URI, or a plain path (treated as a file).
    /// Returns nullptr if the scheme is unknown or the stream cannot be opened.
    std::unique_ptr<IInputStream> open(const std::string& uri) const;

    /// The scheme of `uri` ("" for a plain path; a Windows drive letter such as C:\ is not a scheme).
    static std::string schemeOf(const std::string& uri);

private:
    std::map<std::string, Factory> factories_;
};

} // namespace lyric::core
