#pragma once

#include <QElapsedTimer>
#include <QObject>
#include <QTimer>
#include <QtQml/qqmlregistration.h>

#include "Lyric/core/IdleTimer.hpp"

namespace lyric::ui {

/// Watches the whole application for user input and tells QML when it has
/// been quiet for long enough (while music plays) to show the idle canvas.
/// The rules live in lyric::core::IdleTimer; this class only feeds it events.
class InputIdleTracker : public QObject {
    Q_OBJECT
    QML_ELEMENT

    Q_PROPERTY(bool idle READ idle NOTIFY idleChanged)
    Q_PROPERTY(double timeoutSeconds READ timeoutSeconds WRITE setTimeoutSeconds NOTIFY timeoutChanged)
    Q_PROPERTY(bool playing READ playing WRITE setPlaying NOTIFY playingChanged)

public:
    explicit InputIdleTracker(QObject* parent = nullptr);

    bool idle() const { return idle_; }
    double timeoutSeconds() const { return timer_.timeoutSeconds(); }
    void setTimeoutSeconds(double seconds);
    bool playing() const { return playing_; }
    void setPlaying(bool playing);

    bool eventFilter(QObject* watched, QEvent* event) override;

    /// Counts as user input right now (also used by tests).
    Q_INVOKABLE void poke();

signals:
    void idleChanged();
    void timeoutChanged();
    void playingChanged();

private:
    void tick();

    lyric::core::IdleTimer timer_;
    QElapsedTimer clock_;
    QTimer poll_;
    bool idle_ = false;
    bool playing_ = false;
};

} // namespace lyric::ui
