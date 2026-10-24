#include "MprisBackend.hpp"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QUrl>

namespace lyric::ui {

namespace {
const char* kObjectPath = "/org/mpris/MediaPlayer2";
const char* kPlayerInterface = "org.mpris.MediaPlayer2.Player";
}

// ---------------------------------------------------------------- Player adaptor

MprisPlayerAdaptor::MprisPlayerAdaptor(MprisBackend* backend) : QDBusAbstractAdaptor(backend), backend_(backend) {}

QString MprisPlayerAdaptor::playbackStatus() const {
    const MediaState& s = backend_->state();
    if (!s.hasTrack) {
        return QStringLiteral("Stopped");
    }
    return s.playing ? QStringLiteral("Playing") : QStringLiteral("Paused");
}

QVariantMap MprisPlayerAdaptor::metadata() const {
    const MediaState& s = backend_->state();
    QVariantMap map;
    if (!s.hasTrack) {
        map.insert(QStringLiteral("mpris:trackid"), QVariant::fromValue(QDBusObjectPath(QStringLiteral("/org/mpris/MediaPlayer2/TrackList/NoTrack"))));
        return map;
    }
    map.insert(QStringLiteral("mpris:trackid"), QVariant::fromValue(QDBusObjectPath(backend_->objectPathForTrack())));
    map.insert(QStringLiteral("mpris:length"), QVariant::fromValue<qlonglong>(s.durationUs));
    map.insert(QStringLiteral("xesam:title"), QString::fromStdString(s.title));
    if (!s.artist.empty()) {
        map.insert(QStringLiteral("xesam:artist"), QStringList{QString::fromStdString(s.artist)});
    }
    if (!s.album.empty()) {
        map.insert(QStringLiteral("xesam:album"), QString::fromStdString(s.album));
    }
    if (!s.artFile.empty()) {
        map.insert(QStringLiteral("mpris:artUrl"), QUrl::fromLocalFile(QString::fromStdString(s.artFile)).toString());
    }
    return map;
}

double MprisPlayerAdaptor::volume() const { return backend_->state().volume; }

void MprisPlayerAdaptor::setVolume(double value) {
    MediaCommand c;
    c.kind = MediaCommandKind::SetVolume;
    c.value = value < 0.0 ? 0.0 : (value > 1.0 ? 1.0 : value);
    backend_->send(c);
}

qlonglong MprisPlayerAdaptor::position() const { return backend_->currentPositionUs(); }
bool MprisPlayerAdaptor::canGoNext() const { return backend_->state().canNext; }
bool MprisPlayerAdaptor::canGoPrevious() const { return backend_->state().canPrevious; }
bool MprisPlayerAdaptor::canPlay() const { return backend_->state().hasTrack; }
bool MprisPlayerAdaptor::canPause() const { return backend_->state().hasTrack; }

void MprisPlayerAdaptor::Next() { backend_->send({MediaCommandKind::Next, 0, 0.0}); }
void MprisPlayerAdaptor::Previous() { backend_->send({MediaCommandKind::Previous, 0, 0.0}); }
void MprisPlayerAdaptor::Pause() { backend_->send({MediaCommandKind::Pause, 0, 0.0}); }
void MprisPlayerAdaptor::PlayPause() { backend_->send({MediaCommandKind::PlayPause, 0, 0.0}); }
void MprisPlayerAdaptor::Stop() { backend_->send({MediaCommandKind::Stop, 0, 0.0}); }
void MprisPlayerAdaptor::Play() { backend_->send({MediaCommandKind::Play, 0, 0.0}); }
void MprisPlayerAdaptor::Seek(qlonglong offset) { backend_->send({MediaCommandKind::SeekBy, offset, 0.0}); }

void MprisPlayerAdaptor::SetPosition(const QDBusObjectPath& trackId, qlonglong position) {
    if (trackId.path() == backend_->objectPathForTrack()) {  // ignore requests aimed at a track that is no longer playing
        backend_->send({MediaCommandKind::SeekTo, position, 0.0});
        emit Seeked(position);
    }
}

// ---------------------------------------------------------------- backend

MprisBackend::MprisBackend(QObject* parent) : QObject(parent) {
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) {
        return;
    }
    root_ = new MprisRootAdaptor(this);
    player_ = new MprisPlayerAdaptor(this);
    if (!bus.registerObject(QString::fromLatin1(kObjectPath), this)) {
        return;
    }
    service_ = QStringLiteral("org.mpris.MediaPlayer2.lyric");
    if (!bus.registerService(service_)) {
        // Another Lyric already owns the plain name: MPRIS allows ".instance<pid>" for extra instances.
        service_ = QStringLiteral("org.mpris.MediaPlayer2.lyric.instance%1").arg(QCoreApplication::applicationPid());
        if (!bus.registerService(service_)) {
            service_.clear();
            return;
        }
    }
    registered_ = true;
}

MprisBackend::~MprisBackend() {
    if (registered_) {
        QDBusConnection bus = QDBusConnection::sessionBus();
        bus.unregisterService(service_);
        bus.unregisterObject(QString::fromLatin1(kObjectPath));
    }
}

std::string MprisBackend::description() const {
    if (!registered_) {
        return "MPRIS is unavailable (no D-Bus session bus).";
    }
    return "Desktop media widgets, lock screens, playerctl and media keys through " + service_.toStdString() + ".";
}

QString MprisBackend::objectPathForTrack() const { return trackPath_; }

void MprisBackend::emitChanged(const QVariantMap& changed) {
    if (changed.isEmpty() || !registered_) {
        return;
    }
    QDBusMessage signal = QDBusMessage::createSignal(QString::fromLatin1(kObjectPath),
                                                     QStringLiteral("org.freedesktop.DBus.Properties"),
                                                     QStringLiteral("PropertiesChanged"));
    signal << QString::fromLatin1(kPlayerInterface) << changed << QStringList();
    QDBusConnection::sessionBus().send(signal);
}

void MprisBackend::update(const MediaState& state) {
    if (!registered_ || !player_) {
        state_ = state;  // no bus: nothing to publish, but keep the state consistent
        return;
    }
    const MediaState before = state_;
    if (state.trackId != before.trackId) {
        trackPath_ = QStringLiteral("/org/lyric/track/%1").arg(++trackCounter_);
    }
    state_ = state;
    if (trackPath_.isEmpty()) {
        trackPath_ = QStringLiteral("/org/lyric/track/%1").arg(++trackCounter_);
    }

    QVariantMap changed;
    if (before.hasTrack != state.hasTrack || before.playing != state.playing) {
        changed.insert(QStringLiteral("PlaybackStatus"), player_->playbackStatus());
    }
    if (before.hasTrack != state.hasTrack || before.trackId != state.trackId || before.title != state.title ||
        before.artist != state.artist || before.album != state.album || before.artFile != state.artFile ||
        before.durationUs != state.durationUs) {
        changed.insert(QStringLiteral("Metadata"), player_->metadata());
    }
    if (before.canNext != state.canNext) {
        changed.insert(QStringLiteral("CanGoNext"), state.canNext);
    }
    if (before.canPrevious != state.canPrevious) {
        changed.insert(QStringLiteral("CanGoPrevious"), state.canPrevious);
    }
    if (before.hasTrack != state.hasTrack) {
        changed.insert(QStringLiteral("CanPlay"), state.hasTrack);
        changed.insert(QStringLiteral("CanPause"), state.hasTrack);
    }
    if (before.volume != state.volume) {
        changed.insert(QStringLiteral("Volume"), state.volume);
    }
    emitChanged(changed);
}

} // namespace lyric::ui
