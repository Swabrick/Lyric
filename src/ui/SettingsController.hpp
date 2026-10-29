#pragma once

#include <QObject>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QUrl>
#include <QVariantList>

#include "Lyric/core/SettingsStore.hpp"

namespace lyric::ui {

class PlayerController;

/// The Settings screen's model: every user-changeable option, kept in a
/// SettingsStore (a text file in the app-data folder) and applied to the
/// engine the moment it changes - and again at start-up.
class SettingsController : public QObject {
    Q_OBJECT

    // ---- Equalizer ----
    Q_PROPERTY(bool eqEnabled READ eqEnabled WRITE setEqEnabled NOTIFY changed)
    Q_PROPERTY(QVariantList eqGains READ eqGains NOTIFY changed)         // 10 values in dB, 31 Hz .. 16 kHz
    Q_PROPERTY(QStringList eqBandLabels READ eqBandLabels CONSTANT)
    Q_PROPERTY(QStringList eqPresetNames READ eqPresetNames CONSTANT)
    Q_PROPERTY(QString eqPreset READ eqPreset NOTIFY changed)            // a preset name or "Custom"

    // ---- Headphones and transitions ----
    Q_PROPERTY(QString crossfeed READ crossfeed WRITE setCrossfeed NOTIFY changed)  // off | weak | normal | strong
    Q_PROPERTY(QString transitionMode READ transitionMode WRITE setTransitionMode NOTIFY changed)  // simple | smart
    Q_PROPERTY(double crossfadeSeconds READ crossfadeSeconds WRITE setCrossfadeSeconds NOTIFY changed)
    Q_PROPERTY(bool loudnessMatching READ loudnessMatching WRITE setLoudnessMatching NOTIFY changed)
    Q_PROPERTY(double targetLufs READ targetLufs WRITE setTargetLufs NOTIFY changed)
    Q_PROPERTY(bool beatSync READ beatSync WRITE setBeatSync NOTIFY changed)

    // ---- Interface ----
    Q_PROPERTY(double idleSeconds READ idleSeconds WRITE setIdleSeconds NOTIFY changed)  // 0 = never
    Q_PROPERTY(QString windowMaterial READ windowMaterial WRITE setWindowMaterial NOTIFY changed)  // solid | mica | acrylic
    Q_PROPERTY(QString lastPage READ lastPage WRITE setLastPage NOTIFY lastPageChanged)  // where the app opens when online
    Q_PROPERTY(QString profileName READ profileName WRITE setProfileName NOTIFY changed)
    Q_PROPERTY(QUrl profilePicture READ profilePicture WRITE setProfilePicture NOTIFY changed)

public:
    /// `filePath` is where settings are kept (UTF-8; empty = memory only, for tests).
    explicit SettingsController(PlayerController* player, const QString& filePath, QObject* parent = nullptr);
    ~SettingsController() override;

    bool eqEnabled() const { return eqEnabled_; }
    void setEqEnabled(bool on);
    QVariantList eqGains() const;
    QStringList eqBandLabels() const;
    QStringList eqPresetNames() const;
    QString eqPreset() const { return eqPreset_; }

    QString crossfeed() const { return crossfeed_; }
    void setCrossfeed(const QString& mode);
    QString transitionMode() const { return transitionMode_; }
    void setTransitionMode(const QString& mode);
    double crossfadeSeconds() const { return crossfadeSeconds_; }
    void setCrossfadeSeconds(double seconds);
    bool loudnessMatching() const { return loudnessMatching_; }
    void setLoudnessMatching(bool on);
    double targetLufs() const { return targetLufs_; }
    void setTargetLufs(double lufs);
    bool beatSync() const { return beatSync_; }
    void setBeatSync(bool on);

    double idleSeconds() const { return idleSeconds_; }
    void setIdleSeconds(double seconds);
    QString windowMaterial() const { return windowMaterial_; }
    void setWindowMaterial(const QString& material);
    QString profileName() const { return profileName_; }
    QString lastPage() const { return lastPage_; }
    void setLastPage(const QString& page);
    void setProfileName(const QString& name);
    QUrl profilePicture() const { return profilePicture_; }
    void setProfilePicture(const QUrl& url);

    /// The presets' gains (10 values), empty for an unknown name.
    static QVector<double> presetGains(const QString& name);

public slots:
    /// One band, in dB (clamped to +-12). Makes the preset "Custom".
    void setEqGain(int band, double db);
    void applyEqPreset(const QString& name);
    /// Writes the file now (it is also written shortly after any change).
    void saveNow();

signals:
    void changed();
    void lastPageChanged();

private:
    void loadAll();
    void applyAll();
    void applyEq();
    void applyTransitions();
    void scheduleSave();

    PlayerController* player_;
    lyric::core::SettingsStore store_;
    QTimer saveTimer_;

    bool eqEnabled_ = true;
    double eqDb_[10] = {};
    QString eqPreset_ = QStringLiteral("Flat");
    QString crossfeed_ = QStringLiteral("off");
    QString transitionMode_ = QStringLiteral("simple");
    double crossfadeSeconds_ = 3.0;
    bool loudnessMatching_ = true;
    double targetLufs_ = -16.0;
    bool beatSync_ = true;
    double idleSeconds_ = 20.0;
    QString windowMaterial_ = QStringLiteral("solid");
    QString profileName_;
    QString lastPage_;
    QUrl profilePicture_;
};

} // namespace lyric::ui
