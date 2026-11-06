#pragma once

#include <QObject>
#include <QString>
#include <QTimer>

#include "OsMediaBackend.hpp"

#include <memory>

namespace lyric::ui {

class PlayerController;
class VideoController;

/// Connects the app to the operating system's media controls (Module 6):
/// the keyboard's media keys, headset buttons and - on Linux - MPRIS widgets.
///
/// Outwards: describes what is playing (the video if one is open, else the
/// music) to the platform backend whenever it changes. Inwards: turns a
/// backend's commands (play/pause, next, seek...) into calls on the right
/// controller, always on the GUI thread.
class OsMediaIntegration : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString backend READ backendName CONSTANT)          // "MPRIS", "Media keys", or "None"
    Q_PROPERTY(bool active READ active CONSTANT)
    Q_PROPERTY(QString description READ description CONSTANT)      // one sentence for Settings

public:
    /// `backend` null = the platform's own (MPRIS / media keys), which may itself be unavailable.
    OsMediaIntegration(PlayerController* player, VideoController* video, std::unique_ptr<IOsMediaBackend> backend,
                       QObject* parent = nullptr);
    ~OsMediaIntegration() override;

    QString backendName() const;
    bool active() const { return backend_ && backend_->active(); }
    QString description() const;

    /// What the OS is told right now (exposed for tests).
    MediaState currentState() const;

    /// Pushes the state to the backend if it changed since the last push.
    void refresh();

    /// "Device broadcast status": when off the system is not told WHAT is playing (title, artist, cover);
    /// media keys and headset buttons still work.
    void setBroadcast(bool on);
    bool broadcast() const { return broadcast_; }

private slots:
    void onCommand(int kind, qint64 microseconds, double value);

private:
    void handle(const MediaCommand& command);
    std::string artFileFor(const QString& trackPath);
    qint64 positionUs() const;

    PlayerController* player_;
    VideoController* video_;
    std::unique_ptr<IOsMediaBackend> backend_;
    QTimer timer_;
    MediaState last_;
    bool pushedOnce_ = false;
    bool broadcast_ = true;
    QString artForPath_;
    std::string artFile_;
};

} // namespace lyric::ui
