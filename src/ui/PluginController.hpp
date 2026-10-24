#pragma once

#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantList>

#include "Lyric/core/InputStreamRegistry.hpp"
#include "Lyric/core/PluginManager.hpp"
#include "Lyric/core/SettingsStore.hpp"

namespace lyric::core {
class AudioEngine;
}

namespace lyric::ui {

class PlayerController;

/// The plugin manager screen's model (Settings -> Plugins): the plugins found in
/// the plugin folder, whether each loaded (or why not), a switch per plugin, and
/// the stream sources the player can open. Enabled audio-filter plugins are
/// handed to the audio engine immediately.
class PluginController : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString folder READ folder CONSTANT)
    Q_PROPERTY(QVariantList plugins READ plugins NOTIFY pluginsChanged)
    Q_PROPERTY(QString summary READ summary NOTIFY pluginsChanged)
    Q_PROPERTY(QStringList streamSchemes READ streamSchemes CONSTANT)

public:
    /// `folder` is where plugins are looked for (created if missing); `settingsPath` keeps the on/off choices.
    PluginController(PlayerController* player, const QString& folder, const QString& settingsPath, QObject* parent = nullptr);
    ~PluginController() override;

    QString folder() const { return folder_; }
    /// One entry per library: {name, fileName, type, author, version, loaded, error, enabled}.
    QVariantList plugins() const { return plugins_; }
    QString summary() const { return summary_; }
    QStringList streamSchemes() const;

    lyric::core::InputStreamRegistry& streams() { return streams_; }
    lyric::core::PluginManager& manager() { return manager_; }

public slots:
    void rescan();
    void setEnabled(const QString& name, bool enabled);
    /// Opens the plugin folder in the system file manager.
    void openFolder();

signals:
    void pluginsChanged();
    void message(const QString& text);

private:
    void apply();
    void rebuild();

    PlayerController* player_;
    QString folder_;
    lyric::core::SettingsStore store_;
    lyric::core::PluginManager manager_;
    lyric::core::InputStreamRegistry streams_;
    QVariantList plugins_;
    QString summary_;
};

} // namespace lyric::ui
