#pragma once

#include <map>
#include <string>
#include <string_view>

namespace lyric::core {

/// The application's saved settings: a small typed key/value store kept in a
/// plain text file (`key=value`, one per line, '#' comments). Qt-free so it
/// can be unit tested; the UI's SettingsController wraps it.
///
/// Writing is atomic (a temporary file is written, then renamed over the
/// real one), so a crash mid-save never leaves a half-written settings file.
/// Reading is forgiving: unknown keys are kept, malformed lines are skipped,
/// and a value of the wrong type falls back to the caller's default.
class SettingsStore {
public:
    /// An empty `utf8Path` makes an in-memory store that never touches disk.
    explicit SettingsStore(std::string utf8Path = {});

    /// Reads the file (a missing file is fine: everything is then default).
    /// Returns false only if the file exists but can't be read.
    bool load();

    /// Writes the file. Returns false if it could not be written.
    bool save() const;

    bool contains(std::string_view key) const;
    std::string getString(std::string_view key, const std::string& fallback = {}) const;
    int getInt(std::string_view key, int fallback = 0) const;
    double getDouble(std::string_view key, double fallback = 0.0) const;
    bool getBool(std::string_view key, bool fallback = false) const;

    void setString(std::string_view key, const std::string& value);
    void setInt(std::string_view key, int value);
    void setDouble(std::string_view key, double value);
    void setBool(std::string_view key, bool value);
    void remove(std::string_view key);

    /// True when something changed since the last load()/save().
    bool dirty() const { return dirty_; }

private:
    std::string path_;
    std::map<std::string, std::string, std::less<>> values_;
    mutable bool dirty_ = false;
};

} // namespace lyric::core
