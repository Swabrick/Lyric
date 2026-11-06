#include "Lyric/core/SettingsStore.hpp"

#include "Lyric/core/PathUtil.hpp"

#include <charconv>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <locale>
#include <sstream>
#include <system_error>

namespace lyric::core {

namespace {

std::string escape(const std::string& value) {
    std::string out;
    for (char c : value) {
        if (c == '\\') {
            out += "\\\\";
        } else if (c == '\n') {
            out += "\\n";
        } else if (c == '\r') {
            out += "\\r";
        } else {
            out += c;
        }
    }
    return out;
}

std::string unescape(const std::string& value) {
    std::string out;
    for (std::size_t i = 0; i < value.size(); ++i) {
        if (value[i] == '\\' && i + 1 < value.size()) {
            const char next = value[++i];
            out += next == 'n' ? '\n' : (next == 'r' ? '\r' : next);
        } else {
            out += value[i];
        }
    }
    return out;
}

std::string trim(const std::string& s) {
    const auto first = s.find_first_not_of(" \t\r");
    if (first == std::string::npos) {
        return {};
    }
    const auto last = s.find_last_not_of(" \t\r");
    return s.substr(first, last - first + 1);
}

} // namespace

SettingsStore::SettingsStore(std::string utf8Path) : path_(std::move(utf8Path)) {}

bool SettingsStore::load() {
    values_.clear();
    dirty_ = false;
    if (path_.empty()) {
        return true;
    }
    const auto path = pathFromUtf8(path_);
    std::error_code ec;
    if (!std::filesystem::exists(path, ec)) {
        return true;
    }
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return false;
    }
    std::string line;
    while (std::getline(in, line)) {
        if (line.size() >= 3 && static_cast<unsigned char>(line[0]) == 0xEF) {
            line.erase(0, 3);  // a UTF-8 byte-order mark left by a text editor
        }
        const std::string text = trim(line);
        if (text.empty() || text[0] == '#') {
            continue;
        }
        const auto eq = text.find('=');
        if (eq == std::string::npos || eq == 0) {
            continue;  // malformed: skip
        }
        values_[trim(text.substr(0, eq))] = unescape(text.substr(eq + 1));
    }
    return true;
}

bool SettingsStore::save() const {
    if (path_.empty()) {
        return true;
    }
    const auto path = pathFromUtf8(path_);
    std::error_code ec;
    if (path.has_parent_path()) {
        std::filesystem::create_directories(path.parent_path(), ec);
    }
    auto temp = path;
    temp += ".tmp";
    {
        std::ofstream out(temp, std::ios::binary | std::ios::trunc);
        if (!out) {
            return false;
        }
        out << "# Lyric settings - edited by the app; safe to edit by hand while it is closed.\n";
        for (const auto& [key, value] : values_) {
            out << key << '=' << escape(value) << '\n';
        }
        out.flush();
        if (!out) {
            return false;
        }
    }
    std::filesystem::rename(temp, path, ec);
    if (ec) {
        // Some file systems refuse to rename over an existing file: copy over it instead. The old file is never
        // deleted first, so a failure here leaves the last good settings in place.
        ec.clear();
        std::filesystem::copy_file(temp, path, std::filesystem::copy_options::overwrite_existing, ec);
        if (ec) {
            std::filesystem::remove(temp, ec);
            return false;
        }
        std::filesystem::remove(temp, ec);
    }
    dirty_ = false;
    return true;
}

bool SettingsStore::contains(std::string_view key) const {
    return values_.find(key) != values_.end();
}

std::string SettingsStore::getString(std::string_view key, const std::string& fallback) const {
    const auto it = values_.find(key);
    return it == values_.end() ? fallback : it->second;
}

int SettingsStore::getInt(std::string_view key, int fallback) const {
    const auto it = values_.find(key);
    if (it == values_.end()) {
        return fallback;
    }
    int value = 0;
    const std::string& text = it->second;
    const auto result = std::from_chars(text.data(), text.data() + text.size(), value);
    return (result.ec == std::errc() && result.ptr == text.data() + text.size()) ? value : fallback;
}

double SettingsStore::getDouble(std::string_view key, double fallback) const {
    const auto it = values_.find(key);
    if (it == values_.end()) {
        return fallback;
    }
    char* end = nullptr;
    const double value = std::strtod(it->second.c_str(), &end);  // locale: values are written with "C" formatting
    return (end != it->second.c_str() && *end == '\0') ? value : fallback;
}

bool SettingsStore::getBool(std::string_view key, bool fallback) const {
    const auto it = values_.find(key);
    if (it == values_.end()) {
        return fallback;
    }
    if (it->second == "true" || it->second == "1") {
        return true;
    }
    if (it->second == "false" || it->second == "0") {
        return false;
    }
    return fallback;
}

void SettingsStore::setString(std::string_view key, const std::string& value) {
    const auto it = values_.find(key);
    if (it != values_.end() && it->second == value) {
        return;
    }
    values_[std::string(key)] = value;
    dirty_ = true;
}

void SettingsStore::setInt(std::string_view key, int value) { setString(key, std::to_string(value)); }

void SettingsStore::setDouble(std::string_view key, double value) {
    std::ostringstream text;
    text.imbue(std::locale::classic());
    text.precision(10);
    text << value;
    setString(key, text.str());
}

void SettingsStore::setBool(std::string_view key, bool value) { setString(key, value ? "true" : "false"); }

void SettingsStore::remove(std::string_view key) {
    const auto it = values_.find(key);
    if (it != values_.end()) {
        values_.erase(it);
        dirty_ = true;
    }
}

} // namespace lyric::core
