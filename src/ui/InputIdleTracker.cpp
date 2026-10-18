#include "InputIdleTracker.hpp"

#include <QCoreApplication>
#include <QEvent>

namespace lyric::ui {

InputIdleTracker::InputIdleTracker(QObject* parent) : QObject(parent) {
    clock_.start();
    timer_.input(0);
    poll_.setInterval(250);
    connect(&poll_, &QTimer::timeout, this, &InputIdleTracker::tick);
    poll_.start();
    if (auto* app = QCoreApplication::instance()) {
        app->installEventFilter(this);
    }
}

void InputIdleTracker::setTimeoutSeconds(double seconds) {
    if (seconds == timer_.timeoutSeconds()) {
        return;
    }
    timer_.setTimeoutSeconds(seconds);
    emit timeoutChanged();
    tick();
}

void InputIdleTracker::setPlaying(bool playing) {
    if (playing == playing_) {
        return;
    }
    playing_ = playing;
    emit playingChanged();
    tick();
}

void InputIdleTracker::poke() {
    timer_.input(clock_.elapsed());
    tick();
}

bool InputIdleTracker::eventFilter(QObject* watched, QEvent* event) {
    switch (event->type()) {
        case QEvent::MouseMove:
        case QEvent::MouseButtonPress:
        case QEvent::MouseButtonRelease:
        case QEvent::Wheel:
        case QEvent::KeyPress:
        case QEvent::TouchBegin:
        case QEvent::TabletPress:
            timer_.input(clock_.elapsed());
            if (idle_) {
                tick();  // leave the canvas the moment something happens, not on the next poll
            }
            break;
        default:
            break;
    }
    return QObject::eventFilter(watched, event);
}

void InputIdleTracker::tick() {
    const bool now = timer_.update(clock_.elapsed(), playing_);
    if (now != idle_) {
        idle_ = now;
        emit idleChanged();
    }
}

} // namespace lyric::ui
