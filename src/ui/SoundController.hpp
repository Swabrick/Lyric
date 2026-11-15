#pragma once

#include <QObject>
#include <QPointer>
#include <QString>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

#include <atomic>
#include <memory>

#include "Lyric/core/AudioDeviceManager.hpp"
#include "Lyric/core/BassProcessor.hpp"
#include "Lyric/core/LoudnessNormalizer.hpp"
#include "Lyric/core/SettingsStore.hpp"
#include "Lyric/core/TrackLoudness.hpp"

namespace lyric::ui {

class PlayerController;

/// Everything the Sound screens show and change: the output device, Track Loudness Balance ("Listening level"),
/// the Bass Studio, and the diagnostics. The audio itself is done by the engine's threads; this object only holds
/// the user's choices (saved to sound.ini), pushes them to the engine, and polls the engine's telemetry a few
/// times a second for the screens.
///
/// Device listing and device switching can take a moment on the operating system's side, so they run on a worker
/// thread and the result arrives as a signal: the screens never freeze on them.
class SoundController : public QObject {
    Q_OBJECT

    // ---- output ----
    Q_PROPERTY(QVariantList devices READ devices NOTIFY devicesChanged)
    Q_PROPERTY(QString selectedDeviceId READ selectedDeviceId NOTIFY routeChanged)   // "" = follow the system default
    Q_PROPERTY(QVariantMap route READ route NOTIFY routeChanged)
    Q_PROPERTY(QString routeSummary READ routeSummary NOTIFY routeChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)                               // listing or switching
    Q_PROPERTY(bool autoFallback READ autoFallback WRITE setAutoFallback NOTIFY routeChanged)
    Q_PROPERTY(bool preferredAvailableAgain READ preferredAvailableAgain NOTIFY routeChanged)
    Q_PROPERTY(QString notice READ notice NOTIFY noticeChanged)

    // ---- listening level ----
    Q_PROPERTY(QString levelMode READ levelMode WRITE setLevelMode NOTIFY levelChanged)  // off balanced strong night custom
    Q_PROPERTY(double levelTarget READ levelTarget WRITE setLevelTarget NOTIFY levelChanged)
    Q_PROPERTY(double levelMaxBoost READ levelMaxBoost WRITE setLevelMaxBoost NOTIFY levelChanged)
    Q_PROPERTY(double levelMaxCut READ levelMaxCut WRITE setLevelMaxCut NOTIFY levelChanged)
    Q_PROPERTY(double levelCeiling READ levelCeiling WRITE setLevelCeiling NOTIFY levelChanged)
    Q_PROPERTY(bool levelAlbum READ levelAlbum WRITE setLevelAlbum NOTIFY levelChanged)
    Q_PROPERTY(bool autoHeadroom READ autoHeadroom WRITE setAutoHeadroom NOTIFY levelChanged)
    Q_PROPERTY(QVariantMap levelStatus READ levelStatus NOTIFY telemetryChanged)

    // ---- bass studio ----
    Q_PROPERTY(bool bassEnabled READ bassEnabled WRITE setBassEnabled NOTIFY bassChanged)
    Q_PROPERTY(QString bassCharacter READ bassCharacter WRITE setBassCharacter NOTIFY bassChanged)
    Q_PROPERTY(double bassIntensity READ bassIntensity WRITE setBassIntensity NOTIFY bassChanged)
    Q_PROPERTY(double bassFocus READ bassFocus WRITE setBassFocus NOTIFY bassChanged)
    Q_PROPERTY(double bassPunch READ bassPunch WRITE setBassPunch NOTIFY bassChanged)
    Q_PROPERTY(double bassDeep READ bassDeep WRITE setBassDeep NOTIFY bassChanged)
    Q_PROPERTY(double bassSub READ bassSub WRITE setBassSub NOTIFY bassChanged)
    Q_PROPERTY(bool bassSubsonic READ bassSubsonic WRITE setBassSubsonic NOTIFY bassChanged)
    Q_PROPERTY(bool bassCompareOff READ bassCompareOff WRITE setBassCompareOff NOTIFY bassChanged)
    Q_PROPERTY(QVariantList bassCharacters READ bassCharacters CONSTANT)
    Q_PROPERTY(QVariantList bassCurve READ bassCurve NOTIFY bassChanged)   // response in dB at bassCurveFrequencies
    Q_PROPERTY(QVariantList bassCurveFrequencies READ bassCurveFrequencies CONSTANT)
    Q_PROPERTY(double bassMaxBoostDb READ bassMaxBoostDb NOTIFY bassChanged)

    // ---- diagnostics ----
    Q_PROPERTY(QVariantMap diagnostics READ diagnostics NOTIFY telemetryChanged)
    Q_PROPERTY(bool watching READ watching WRITE setWatching NOTIFY watchingChanged)  // true while a live screen is open

public:
    /// `settingsFile` is sound.ini, `loudnessFile` the remembered loudness measurements.
    SoundController(PlayerController* player, const QString& settingsFile, const QString& loudnessFile, QObject* parent = nullptr);
    ~SoundController() override;

    QVariantList devices() const { return devices_; }
    QString selectedDeviceId() const { return QString::fromStdString(deviceId_); }
    QVariantMap route() const { return route_; }
    QString routeSummary() const;
    bool busy() const { return busy_ > 0; }
    bool autoFallback() const { return autoFallback_; }
    void setAutoFallback(bool on);
    bool preferredAvailableAgain() const { return preferredAvailableAgain_; }
    QString notice() const { return notice_; }

    QString levelMode() const { return QString::fromUtf8(core::loudnessModeName(level_.mode)); }
    void setLevelMode(const QString& mode);
    double levelTarget() const { return level_.customTargetLufs; }
    void setLevelTarget(double lufs);
    double levelMaxBoost() const { return level_.customMaxBoostDb; }
    void setLevelMaxBoost(double db);
    double levelMaxCut() const { return level_.customMaxCutDb; }
    void setLevelMaxCut(double db);
    double levelCeiling() const { return level_.ceilingDbtp; }
    void setLevelCeiling(double dbtp);
    bool levelAlbum() const { return level_.albumMode; }
    void setLevelAlbum(bool on);
    bool autoHeadroom() const { return autoHeadroom_; }
    void setAutoHeadroom(bool on);
    QVariantMap levelStatus() const { return levelStatus_; }

    bool bassEnabled() const { return bass_.enabled; }
    void setBassEnabled(bool on);
    QString bassCharacter() const { return QString::fromStdString(bass_.character); }
    void setBassCharacter(const QString& id);
    double bassIntensity() const { return bass_.intensity; }
    void setBassIntensity(double v);
    double bassFocus() const { return bass_.focus; }
    void setBassFocus(double v);
    double bassPunch() const { return bass_.punch; }
    void setBassPunch(double v);
    double bassDeep() const { return bass_.deep; }
    void setBassDeep(double v);
    double bassSub() const { return bass_.sub; }
    void setBassSub(double v);
    bool bassSubsonic() const { return bass_.subsonicProtection; }
    void setBassSubsonic(bool on);
    bool bassCompareOff() const { return bassCompareOff_; }
    void setBassCompareOff(bool off);
    QVariantList bassCharacters() const;
    QVariantList bassCurve() const { return bassCurve_; }
    QVariantList bassCurveFrequencies() const;
    double bassMaxBoostDb() const { return bassMaxBoostDb_; }
    Q_INVOKABLE void resetBass();

    QVariantMap diagnostics() const { return diagnostics_; }
    bool watching() const { return watching_; }
    void setWatching(bool on);

    /// Re-reads the device list (on a worker thread).
    Q_INVOKABLE void refreshDevices();
    /// Chooses a device ("" = follow the system default). Opens and checks it first; keeps the old route on failure.
    Q_INVOKABLE void selectDevice(const QString& id);
    /// Back to the saved device after a fallback.
    Q_INVOKABLE void switchBackToPreferred();
    /// What a mode stands for: {target, boost, cut, ceiling} (for showing the presets' numbers).
    Q_INVOKABLE QVariantMap levelPreset(const QString& mode) const;
    /// The diagnostics as plain text, for a bug report.
    Q_INVOKABLE QString diagnosticsReport() const;
    Q_INVOKABLE void copyDiagnostics() const;

signals:
    void devicesChanged();
    void routeChanged();
    void busyChanged();
    void noticeChanged();
    void levelChanged();
    void bassChanged();
    void telemetryChanged();
    void watchingChanged();

private:
    void load();
    void applyAll();
    void applyLevel();
    void applyBass();
    void scheduleSave();
    void saveNow();
    void poll();
    void setNotice(const QString& text);
    void addBusy(int delta);
    void rebuildBassCurve();
    void adoptListing(const core::AudioDeviceManager::Listing& listing);
    void updateRoute();

    PlayerController* player_;
    core::SettingsStore store_;
    QTimer saveTimer_;
    QTimer pollTimer_;
    std::shared_ptr<core::LoudnessCache> loudnessCache_;

    std::string deviceId_;          // the user's choice ("" = default)
    bool autoFallback_ = true;
    bool preferredAvailableAgain_ = false;
    bool deviceKnownMissing_ = false;
    QVariantList devices_;
    QVariantMap route_;
    QString notice_;
    int busy_ = 0;
    quint64 listGeneration_ = 0;

    core::LoudnessSettings level_;
    bool autoHeadroom_ = true;
    QVariantMap levelStatus_;

    core::BassSettings bass_;
    bool bassCompareOff_ = false;
    QVariantList bassCurve_;
    double bassMaxBoostDb_ = 0.0;

    QVariantMap diagnostics_;
    bool watching_ = false;
    int fallbackAttempts_ = 0;
    std::atomic<int> workers_{0};
};

}  // namespace lyric::ui
