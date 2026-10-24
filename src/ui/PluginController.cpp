#include "PluginController.hpp"

#include "PlayerController.hpp"

#include "Lyric/core/AudioEngine.hpp"
#include "Lyric/core/PathUtil.hpp"

#include <QDesktopServices>
#include <QDir>
#include <QUrl>

#include <set>

namespace lyric::ui {

namespace {
std::string utf8(const QString& s) {
    const QByteArray b = s.toUtf8();
    return std::string(b.constData(), static_cast<std::size_t>(b.size()));
}
QString fromUtf8(const std::string& s) {
    return QString::fromUtf8(s.c_str(), static_cast<qsizetype>(s.size()));
}
}

PluginController::PluginController(PlayerController* player, const QString& folder, const QString& settingsPath, QObject* parent)
    : QObject(parent), player_(player), folder_(QDir::cleanPath(folder)), store_(utf8(settingsPath)) {
    QDir().mkpath(folder_);
    store_.load();
    std::set<std::string> disabled;
    const int count = store_.getInt("plugins.disabled.count", 0);
    for (int i = 0; i < count; ++i) {
        const std::string name = store_.getString("plugins.disabled." + std::to_string(i));
        if (!name.empty()) {
            disabled.insert(name);
        }
    }
    manager_.setDisabledNames(std::move(disabled));
    rescan();
}

PluginController::~PluginController() {
    // The engine must not keep using libraries that are about to be unloaded.
    if (player_) {
        player_->engine().setPluginFilters({});
    }
}

QStringList PluginController::streamSchemes() const {
    QStringList list;
    for (const std::string& s : streams_.schemes()) {
        list << fromUtf8(s);
    }
    return list;
}

void PluginController::rescan() {
    if (player_) {
        player_->engine().setPluginFilters({});  // release the old libraries before they are replaced
    }
    manager_.scan(lyric::core::pathFromUtf8(utf8(folder_)));
    rebuild();
    apply();
    emit pluginsChanged();
}

void PluginController::apply() {
    if (player_) {
        player_->engine().setPluginFilters(manager_.enabledOfType(LYRIC_PLUGIN_TYPE_AUDIO_FILTER));
    }
}

void PluginController::rebuild() {
    QVariantList list;
    for (const auto& p : manager_.plugins()) {
        QVariantMap row;
        row[QStringLiteral("name")] = p.loaded ? fromUtf8(p.name) : fromUtf8(p.fileName);
        row[QStringLiteral("fileName")] = fromUtf8(p.fileName);
        row[QStringLiteral("type")] = fromUtf8(p.typeName);
        row[QStringLiteral("author")] = fromUtf8(p.author);
        row[QStringLiteral("version")] = fromUtf8(p.version);
        row[QStringLiteral("loaded")] = p.loaded;
        row[QStringLiteral("error")] = fromUtf8(p.error);
        row[QStringLiteral("enabled")] = p.enabled;
        // Only audio filters take effect so far; the others are listed but have nothing to plug into yet.
        row[QStringLiteral("active")] = p.loaded && p.enabled && p.type == LYRIC_PLUGIN_TYPE_AUDIO_FILTER;
        list << row;
    }
    plugins_ = list;
    const std::size_t total = manager_.plugins().size();
    const std::size_t loaded = manager_.loadedCount();
    if (total == 0) {
        summary_ = tr("No plugins found. Put plugin libraries in the plugin folder.");
    } else if (loaded == total) {
        summary_ = tr("%n plugin(s) loaded", "", static_cast<int>(loaded));
    } else {
        summary_ = tr("%1 of %2 loaded; the rest could not be used").arg(loaded).arg(total);
    }
}

void PluginController::setEnabled(const QString& name, bool enabled) {
    if (!manager_.setEnabled(utf8(name), enabled)) {
        return;
    }
    const auto& disabled = manager_.disabledNames();
    store_.setInt("plugins.disabled.count", static_cast<int>(disabled.size()));
    int i = 0;
    for (const std::string& n : disabled) {
        store_.setString("plugins.disabled." + std::to_string(i++), n);
    }
    store_.save();
    rebuild();
    apply();
    emit pluginsChanged();
}

void PluginController::openFolder() {
    if (!QDesktopServices::openUrl(QUrl::fromLocalFile(folder_))) {
        emit message(tr("Could not open %1").arg(folder_));
    }
}

} // namespace lyric::ui
