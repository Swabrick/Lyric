#pragma once

// Linux only: MPRIS v2 (org.mpris.MediaPlayer2) over D-Bus, which is what desktop
// media widgets, lock screens, KDE Connect, playerctl and keyboard media keys
// (through the desktop environment) talk to.

#include "OsMediaBackend.hpp"

#include <QDBusAbstractAdaptor>
#include <QDBusObjectPath>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantMap>

namespace lyric::ui {

class MprisBackend;

/// org.mpris.MediaPlayer2: the application itself.
class MprisRootAdaptor : public QDBusAbstractAdaptor {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.mpris.MediaPlayer2")
    Q_PROPERTY(bool CanQuit READ canQuit)
    Q_PROPERTY(bool CanRaise READ canRaise)
    Q_PROPERTY(bool HasTrackList READ hasTrackList)
    Q_PROPERTY(QString Identity READ identity)
    Q_PROPERTY(QString DesktopEntry READ desktopEntry)
    Q_PROPERTY(QStringList SupportedUriSchemes READ supportedUriSchemes)
    Q_PROPERTY(QStringList SupportedMimeTypes READ supportedMimeTypes)

public:
    explicit MprisRootAdaptor(QObject* parent) : QDBusAbstractAdaptor(parent) {}
    bool canQuit() const { return false; }
    bool canRaise() const { return false; }
    bool hasTrackList() const { return false; }
    QString identity() const { return QStringLiteral("Lyric"); }
    QString desktopEntry() const { return QStringLiteral("lyric"); }
    QStringList supportedUriSchemes() const { return {QStringLiteral("file")}; }
    QStringList supportedMimeTypes() const { return {}; }

public slots:
    void Quit() {}
    void Raise() {}
};

/// org.mpris.MediaPlayer2.Player: transport and what is playing.
class MprisPlayerAdaptor : public QDBusAbstractAdaptor {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.mpris.MediaPlayer2.Player")
    Q_PROPERTY(QString PlaybackStatus READ playbackStatus)
    Q_PROPERTY(QString LoopStatus READ loopStatus WRITE setLoopStatus)
    Q_PROPERTY(double Rate READ rate WRITE setRate)
    Q_PROPERTY(bool Shuffle READ shuffle WRITE setShuffle)
    Q_PROPERTY(QVariantMap Metadata READ metadata)
    Q_PROPERTY(double Volume READ volume WRITE setVolume)
    Q_PROPERTY(qlonglong Position READ position)
    Q_PROPERTY(double MinimumRate READ minimumRate)
    Q_PROPERTY(double MaximumRate READ maximumRate)
    Q_PROPERTY(bool CanGoNext READ canGoNext)
    Q_PROPERTY(bool CanGoPrevious READ canGoPrevious)
    Q_PROPERTY(bool CanPlay READ canPlay)
    Q_PROPERTY(bool CanPause READ canPause)
    Q_PROPERTY(bool CanSeek READ canSeek)
    Q_PROPERTY(bool CanControl READ canControl)

public:
    explicit MprisPlayerAdaptor(MprisBackend* backend);

    QString playbackStatus() const;
    QString loopStatus() const { return QStringLiteral("None"); }
    void setLoopStatus(const QString&) {}
    double rate() const { return 1.0; }
    void setRate(double) {}
    bool shuffle() const { return false; }
    void setShuffle(bool) {}
    QVariantMap metadata() const;
    double volume() const;
    void setVolume(double value);
    qlonglong position() const;
    double minimumRate() const { return 1.0; }
    double maximumRate() const { return 1.0; }
    bool canGoNext() const;
    bool canGoPrevious() const;
    bool canPlay() const;
    bool canPause() const;
    bool canSeek() const { return true; }
    bool canControl() const { return true; }

public slots:
    void Next();
    void Previous();
    void Pause();
    void PlayPause();
    void Stop();
    void Play();
    void Seek(qlonglong offsetMicroseconds);
    void SetPosition(const QDBusObjectPath& trackId, qlonglong positionMicroseconds);
    void OpenUri(const QString&) {}

signals:
    void Seeked(qlonglong positionMicroseconds);

private:
    MprisBackend* backend_;
};

class MprisBackend final : public QObject, public IOsMediaBackend {
    Q_OBJECT
public:
    explicit MprisBackend(QObject* parent = nullptr);
    ~MprisBackend() override;

    std::string name() const override { return "MPRIS"; }
    bool active() const override { return registered_; }
    std::string description() const override;
    void setCommandHandler(CommandHandler handler) override { handler_ = std::move(handler); }
    void setPositionProvider(PositionProvider provider) override { position_ = std::move(provider); }
    void update(const MediaState& state) override;

    /// The bus name actually claimed (the plain one is taken if another Lyric runs).
    QString serviceName() const { return service_; }

    // ---- used by the adaptors ----
    const MediaState& state() const { return state_; }
    std::int64_t currentPositionUs() const { return position_ ? position_() : 0; }
    void send(const MediaCommand& command) { if (handler_) handler_(command); }
    QString objectPathForTrack() const;

private:
    void emitChanged(const QVariantMap& changed);

    bool registered_ = false;
    QString service_;
    MediaState state_;
    CommandHandler handler_;
    PositionProvider position_;
    MprisRootAdaptor* root_ = nullptr;
    MprisPlayerAdaptor* player_ = nullptr;
    int trackCounter_ = 0;
    QString trackPath_;
};

} // namespace lyric::ui
