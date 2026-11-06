#include "OsMediaIntegration.hpp"

#include "CoverImageProvider.hpp"
#include "PlayerController.hpp"
#include "VideoController.hpp"

#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QImage>
#include <QMetaObject>
#include <QStandardPaths>

#include <algorithm>

namespace lyric::ui {

namespace {
std::string utf8(const QString& s) {
    const QByteArray b = s.toUtf8();
    return std::string(b.constData(), static_cast<std::size_t>(b.size()));
}
}

OsMediaIntegration::OsMediaIntegration(PlayerController* player, VideoController* video,
                                       std::unique_ptr<IOsMediaBackend> backend, QObject* parent)
    : QObject(parent), player_(player), video_(video), backend_(backend ? std::move(backend) : createPlatformMediaBackend()) {
    if (backend_) {
        // Commands may arrive on any thread (WinRT, D-Bus): hop to the GUI thread before touching the controllers.
        backend_->setCommandHandler([this](const MediaCommand& c) {
            QMetaObject::invokeMethod(this, "onCommand", Qt::QueuedConnection, Q_ARG(int, static_cast<int>(c.kind)),
                                      Q_ARG(qint64, static_cast<qint64>(c.microseconds)), Q_ARG(double, c.value));
        });
        backend_->setPositionProvider([this] { return static_cast<std::int64_t>(positionUs()); });
    }
    timer_.setInterval(400);
    connect(&timer_, &QTimer::timeout, this, &OsMediaIntegration::refresh);
    timer_.start();
    refresh();
}

OsMediaIntegration::~OsMediaIntegration() {
    timer_.stop();
}

QString OsMediaIntegration::backendName() const {
    return backend_ ? QString::fromStdString(backend_->name()) : QStringLiteral("None");
}

QString OsMediaIntegration::description() const {
    return backend_ ? QString::fromStdString(backend_->description())
                    : tr("No system media controls on this platform.");
}

qint64 OsMediaIntegration::positionUs() const {
    if (video_ && video_->active()) {
        return static_cast<qint64>(video_->position() * 1e6);
    }
    return player_ ? static_cast<qint64>(player_->position() * 1e6) : 0;
}

std::string OsMediaIntegration::artFileFor(const QString& trackPath) {
    if (trackPath == artForPath_) {
        return artFile_;
    }
    artForPath_ = trackPath;
    artFile_.clear();
    const QImage cover = CoverImageProvider::loadCover(trackPath);
    if (cover.isNull()) {
        return artFile_;
    }
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + QStringLiteral("/media-art");
    QDir().mkpath(dir);
    const QString name = QString::fromLatin1(QCryptographicHash::hash(trackPath.toUtf8(), QCryptographicHash::Sha1).toHex()) + QStringLiteral(".png");
    const QString file = dir + QLatin1Char('/') + name;
    if (QFileInfo::exists(file) || cover.scaled(512, 512, Qt::KeepAspectRatio, Qt::SmoothTransformation).save(file, "PNG")) {
        artFile_ = utf8(file);
    }
    return artFile_;
}

MediaState OsMediaIntegration::currentState() const {
    MediaState s;
    if (video_ && video_->active()) {
        s.hasTrack = true;
        s.playing = video_->playing();
        s.title = utf8(video_->title());
        s.artist = utf8(video_->subtitle());
        s.trackId = "video:" + utf8(video_->title());
        s.durationUs = static_cast<std::int64_t>(video_->duration() * 1e6);
        s.canNext = video_->hasNext();
        s.canPrevious = true;
        s.volume = video_->volume();
        return s;
    }
    if (player_ && player_->hasTrack()) {
        s.hasTrack = true;
        s.playing = player_->playing();
        s.title = utf8(player_->title());
        s.artist = utf8(player_->artist());
        s.album = utf8(player_->album());
        s.trackId = utf8(player_->currentPath());
        s.durationUs = static_cast<std::int64_t>(player_->duration() * 1e6);
        s.canNext = player_->queue()->rowCount() > 1;
        s.canPrevious = true;
        s.volume = player_->volume();
    }
    return s;
}

void OsMediaIntegration::refresh() {
    if (!backend_) {
        return;
    }
    MediaState state = currentState();
    if (state.hasTrack && state.trackId.rfind("video:", 0) != 0) {
        state.artFile = const_cast<OsMediaIntegration*>(this)->artFileFor(player_->currentPath());
    }
    if (!broadcast_ && state.hasTrack) {
        // Keep the transport (play/pause/next) alive, but say nothing about the song.
        state.title = "Lyric";
        state.artist.clear();
        state.album.clear();
        state.artFile.clear();
        state.trackId = "lyric:hidden";
    }
    if (pushedOnce_ && state.sameAs(last_)) {
        return;
    }
    last_ = state;
    pushedOnce_ = true;
    backend_->update(state);
}

void OsMediaIntegration::setBroadcast(bool on) {
    if (on == broadcast_) {
        return;
    }
    broadcast_ = on;
    pushedOnce_ = false;  // tell the system again, with or without the details
    refresh();
}

void OsMediaIntegration::onCommand(int kind, qint64 microseconds, double value) {
    MediaCommand command;
    command.kind = static_cast<MediaCommandKind>(kind);
    command.microseconds = microseconds;
    command.value = value;
    handle(command);
    refresh();
}

void OsMediaIntegration::handle(const MediaCommand& command) {
    const bool onVideo = video_ && video_->active();
    switch (command.kind) {
        case MediaCommandKind::Play:
            if (onVideo) {
                video_->play();
            } else if (player_ && !player_->playing()) {
                player_->togglePlay();
            }
            break;
        case MediaCommandKind::Pause:
            if (onVideo) {
                video_->pause();
            } else if (player_) {
                player_->pause();
            }
            break;
        case MediaCommandKind::PlayPause:
            if (onVideo) {
                video_->togglePause();
            } else if (player_) {
                player_->togglePlay();
            }
            break;
        case MediaCommandKind::Stop:
            if (onVideo) {
                video_->pause();
                video_->seek(0.0);
            } else if (player_) {
                player_->pause();
                player_->seek(0.0);
            }
            break;
        case MediaCommandKind::Next:
            if (onVideo) {
                video_->next();
            } else if (player_) {
                player_->next();
            }
            break;
        case MediaCommandKind::Previous:
            if (onVideo) {
                video_->previous();
            } else if (player_) {
                player_->previous();
            }
            break;
        case MediaCommandKind::SeekTo:
            if (onVideo) {
                video_->seek(static_cast<double>(command.microseconds) / 1e6);
            } else if (player_) {
                player_->seek(static_cast<double>(command.microseconds) / 1e6);
            }
            break;
        case MediaCommandKind::SeekBy:
            if (onVideo) {
                video_->seekBy(static_cast<double>(command.microseconds) / 1e6);
            } else if (player_) {
                player_->seek(player_->position() + static_cast<double>(command.microseconds) / 1e6);
            }
            break;
        case MediaCommandKind::SetVolume:
            if (onVideo) {
                video_->setVolume(command.value);
            } else if (player_) {
                player_->setVolume(command.value);
            }
            break;
    }
}

} // namespace lyric::ui
