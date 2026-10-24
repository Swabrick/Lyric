#include "Lyric/core/InputStreamRegistry.hpp"

#include "Lyric/core/InputStreams.hpp"
#include "Lyric/core/PathUtil.hpp"

#include <algorithm>
#include <cctype>

namespace lyric::core {

namespace {

std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

int hexValue(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return 10 + c - 'a';
    if (c >= 'A' && c <= 'F') return 10 + c - 'A';
    return -1;
}

std::string percentDecode(const std::string& s) {
    std::string out;
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '%' && i + 2 < s.size() + 0 && hexValue(s[i + 1]) >= 0 && hexValue(s[i + 2]) >= 0) {
            out += static_cast<char>(hexValue(s[i + 1]) * 16 + hexValue(s[i + 2]));
            i += 2;
        } else {
            out += s[i];
        }
    }
    return out;
}

/// "file:///C:/Music/a%20b.mp3" -> "C:/Music/a b.mp3";  "file:///home/x/a.mp3" -> "/home/x/a.mp3"
std::string pathFromFileUri(const std::string& uri) {
    std::string rest = uri.substr(7);          // after "file://"
    if (!rest.empty() && rest[0] != '/') {     // "file://host/path": keep only the path part
        const auto slash = rest.find('/');
        rest = slash == std::string::npos ? std::string() : rest.substr(slash);
    }
    rest = percentDecode(rest);
    if (rest.size() >= 3 && rest[0] == '/' && std::isalpha(static_cast<unsigned char>(rest[1])) && rest[2] == ':') {
        rest.erase(0, 1);                      // "/C:/..." -> "C:/..."
    }
    return rest;
}

} // namespace

InputStreamRegistry::InputStreamRegistry() {
    registerScheme("file", [](const std::string& uri) -> std::unique_ptr<IInputStream> {
        const std::string path = lower(uri.substr(0, 7)) == "file://" ? pathFromFileUri(uri) : uri;
        return FileInputStream::open(pathFromUtf8(path));
    });
}

void InputStreamRegistry::registerScheme(const std::string& scheme, Factory factory) {
    factories_[lower(scheme)] = std::move(factory);
}

bool InputStreamRegistry::hasScheme(const std::string& scheme) const {
    return factories_.count(lower(scheme)) > 0;
}

std::vector<std::string> InputStreamRegistry::schemes() const {
    std::vector<std::string> out;
    for (const auto& [name, factory] : factories_) {
        out.push_back(name);
    }
    return out;
}

std::string InputStreamRegistry::schemeOf(const std::string& uri) {
    const auto colon = uri.find("://");
    if (colon == std::string::npos || colon == 0) {
        return {};
    }
    for (std::size_t i = 0; i < colon; ++i) {
        const unsigned char c = static_cast<unsigned char>(uri[i]);
        if (!(std::isalnum(c) || c == '+' || c == '-' || c == '.')) {
            return {};
        }
    }
    return lower(uri.substr(0, colon));
}

std::unique_ptr<IInputStream> InputStreamRegistry::open(const std::string& uri) const {
    std::string scheme = schemeOf(uri);
    if (scheme.empty()) {
        scheme = "file";  // a plain path (including "C:\\Music\\a.mp3")
    }
    const auto it = factories_.find(scheme);
    if (it == factories_.end() || !it->second) {
        return nullptr;
    }
    return it->second(uri);
}

} // namespace lyric::core
