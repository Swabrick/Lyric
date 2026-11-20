#pragma once

#include <QObject>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>

#include "Lyric/core/ContextDeck.hpp"
#include "Lyric/core/QueueFeeder.hpp"
#include "Lyric/video/IVideoBackend.hpp"
#include "Lyric/video/OverlayVisibility.hpp"
#include "Lyric/video/PlaybackStateStore.hpp"
#include "Lyric/video/VideoSession.hpp"

#include <QElapsedTimer>
#include <functional>
#include "Lyric/core/VideoQueue.hpp"

#include <QHash>

#include <memory>
#include <vector>

namespace lyric::ui {

/// Everything the video screen shows and does: the playing video (through an
/// IVideoBackend - libmpv in the app, a fake in tests), the audio / subtitle
/// track menus, the playlist (next / previous / shuffle / repeat), "continue
/// watching" and when the on-screen controls are visible.
///
/// The picture is drawn by the backend into a native window supplied by
/// VideoSurface (attachSurface()); until that exists a requested video waits.
class VideoController : public QObject {
    Q_OBJECT

    Q_PROPERTY(bool active READ active NOTIFY stateChanged)               // a video is open
    Q_PROPERTY(bool playing READ playing NOTIFY stateChanged)
    Q_PROPERTY(double position READ position NOTIFY positionChanged)
    Q_PROPERTY(double duration READ duration NOTIFY stateChanged)
    Q_PROPERTY(QString title READ title NOTIFY stateChanged)
    Q_PROPERTY(QString subtitle READ subtitle NOTIFY stateChanged)        // e.g. the show and episode
    Q_PROPERTY(QStringList badges READ badges NOTIFY stateChanged)        // "4K", "HDR", ...
    Q_PROPERTY(QString hwdec READ hwdec NOTIFY stateChanged)              // "d3d11va", or "software"
    Q_PROPERTY(QVariantList audioTracks READ audioTracks NOTIFY tracksChanged)
    Q_PROPERTY(QVariantList subtitleTracks READ subtitleTracks NOTIFY tracksChanged)
    Q_PROPERTY(double subtitleDelay READ subtitleDelay NOTIFY tracksChanged)
    Q_PROPERTY(double volume READ volume WRITE setVolume NOTIFY volumeChanged)  // 0..1
    Q_PROPERTY(bool shuffle READ shuffle WRITE setShuffle NOTIFY modesChanged)
    Q_PROPERTY(QString repeat READ repeat WRITE setRepeat NOTIFY modesChanged)   // off | all | one
    Q_PROPERTY(bool hasNext READ hasNext NOTIFY stateChanged)
    Q_PROPERTY(bool overlayVisible READ overlayVisible NOTIFY overlayChanged)
    Q_PROPERTY(QString error READ error NOTIFY stateChanged)
    Q_PROPERTY(QVariantList continueWatching READ continueWatching NOTIFY continueChanged)
    Q_PROPERTY(QString thumb READ thumb NOTIFY stateChanged)               // the picture of the video that is open
    Q_PROPERTY(QString currentKey READ currentKey NOTIFY stateChanged)     // its path or address
    Q_PROPERTY(bool lastStartAutomatic READ lastStartAutomatic NOTIFY stateChanged)  // the last video began by itself (queue, autoplay)
    Q_PROPERTY(QVariantList queue READ queue NOTIFY queueChanged)          // the "Up next" list (chosen by the person)
    Q_PROPERTY(QVariantList suggestions READ suggestions NOTIFY queueChanged)
    Q_PROPERTY(bool autoplay READ autoplay WRITE setAutoplay NOTIFY queueChanged)

public:
    /// `backend` null = the real libmpv player.
    explicit VideoController(std::unique_ptr<lyric::video::IVideoBackend> backend = nullptr, QObject* parent = nullptr);
    ~VideoController() override;

    /// Where "continue watching" state is kept (SQLite). Without it nothing is remembered.
    bool setStateStore(const QString& dbPath);

    bool active() const { return session_ && session_->active(); }
    bool playing() const;
    double position() const { return position_; }
    double duration() const { return duration_; }
    QString title() const { return title_; }
    QString subtitle() const { return subtitle_; }
    QStringList badges() const { return badges_; }
    QString hwdec() const { return hwdec_; }
    QVariantList audioTracks() const { return audioTracks_; }
    QVariantList subtitleTracks() const { return subtitleTracks_; }
    double subtitleDelay() const { return subtitleDelay_; }
    double volume() const { return volume_; }
    void setVolume(double v);
    bool shuffle() const { return feeder_->shuffle(); }
    void setShuffle(bool on);
    QString repeat() const;
    void setRepeat(const QString& mode);
    bool hasNext() const;
    bool overlayVisible() const { return overlayVisible_; }
    QString error() const { return error_; }
    QVariantList continueWatching() const { return continueWatching_; }
    QString thumb() const { return thumb_; }
    QString currentKey() const { return currentPath_; }
    bool lastStartAutomatic() const { return lastStartAutomatic_; }
    QVariantList queue() const;
    QVariantList suggestions() const { return suggestions_; }
    bool autoplay() const { return autoplay_; }
    void setAutoplay(bool on);

    /// The videos to suggest when the queue and playlist run out (the feed's videos): maps with videoId, title,
    /// subtitle (channel), thumb and duration (text). Called on the GUI thread.
    using SuggestionsProvider = std::function<QVariantList()>;
    void setSuggestionsProvider(SuggestionsProvider provider) { suggestionsProvider_ = std::move(provider); }

    /// What follows a finished file when the playlist has nothing more (the
    /// next episode of a series). Returns "" for nothing.
    void setNextProvider(std::function<QString(const QString& currentPath)> provider) { nextProvider_ = std::move(provider); }
    /// A nicer second line for a file (e.g. "Show - S01E05"), or "".
    void setSubtitleProvider(std::function<QString(const QString& path)> provider) { subtitleProvider_ = std::move(provider); }

    /// Finds the direct picture and sound streams of a YouTube address, so the video starts at once instead of
    /// waiting for the player to look the address up. `done(ok, video, audio, userAgent)` may be called at once
    /// or later (always on the GUI thread); with ok == false the player is given the address itself, as before.
    using StreamsDone = std::function<void(bool ok, QString video, QString audio, QString userAgent)>;
    using StreamResolver = std::function<void(const QString& url, StreamsDone done)>;
    void setStreamResolver(StreamResolver resolver) { streamResolver_ = std::move(resolver); }

    lyric::video::IVideoBackend& backend() { return *backend_; }
    /// Saved resume info for one file, for the Series screen: {position, duration, fraction}; empty map if none.
    Q_INVOKABLE QVariantMap resumeInfo(const QString& path) const;

public slots:
    /// The native window the picture is drawn into (called by VideoSurface). 0 = it went away.
    void attachSurface(quintptr windowHandle);

    /// Opens one video (resuming it if it was watched before).
    void open(const QString& path);
    /// Same, for a dropped / command-line file URL.
    void openUrl(const QUrl& url);
    /// Opens a list: plays `paths[startIndex]` and then continues through the list.
    void openList(const QString& contextKey, const QStringList& paths, int startIndex);
    void close();

    // ---- The watch queue ("Up next") ----
    /// Plays an online video (a feed item: videoId, title, subtitle, thumb, duration) or a file ({path, title}) now;
    /// the Up next list stays as it is.
    void playItem(const QVariantMap& item);
    /// Adds it to the end of / the front of the Up next list.
    void queueItem(const QVariantMap& item);
    void queueItemNext(const QVariantMap& item);
    void removeFromQueue(int index);
    void moveInQueue(int from, int to);
    void clearQueue();
    /// Plays the entry at `index` of the Up next list (the ones before it are skipped).
    void playFromQueue(int index);
    /// Plays / queues the suggestion at `index`.
    void playSuggestion(int index);
    void queueSuggestion(int index);
    /// Looks the suggestions up again (the feed may have changed).
    void refreshSuggestions();

    void togglePause();
    void play();
    void pause();
    void seek(double seconds);          // absolute
    void seekBy(double deltaSeconds);   // relative
    void next();
    void previous();
    void selectAudio(int id);
    void selectSubtitle(int id);        // 0 = off
    void adjustSubtitleDelay(double deltaSeconds);
    void resetSubtitleDelay();

    // ---- On-screen controls ----
    void userActivity();                // mouse moved / key pressed
    void setPointerOnControls(bool on);
    void setMenuOpen(bool open);

    void refreshContinueWatching();

    /// Advances the controller by one step (normally driven by its timer; tests call it directly).
    void tick();

signals:
    void queueChanged();
    void stateChanged();
    void positionChanged();
    void tracksChanged();
    void volumeChanged();
    void modesChanged();
    void overlayChanged();
    void continueChanged();
    /// A video was opened (the audio player should pause).
    void started(const QString& path);
    /// The video playback finished and nothing follows.
    void ended();
    void message(const QString& text);

private:
    void startFile(const QString& path);
    /// Hands the video to the player: from `video` + `audio` when given, else from `path` itself.
    void launch(const QString& path, const QString& video, const QString& audio, const QString& userAgent);
    void startPending();
    void refreshTracks();
    void refreshInfo();
    std::int64_t nowMs() const;

    std::unique_ptr<lyric::video::IVideoBackend> backend_;
    std::unique_ptr<lyric::video::PlaybackStateStore> store_;
    std::unique_ptr<lyric::video::VideoSession> session_;
    std::unique_ptr<lyric::core::ContextDeck> deck_;
    std::unique_ptr<lyric::core::QueueFeeder> feeder_;
    lyric::video::OverlayVisibility overlay_;

    QTimer timer_;
    QElapsedTimer clock_;
    bool surfaceAttached_ = false;
    bool backendReady_ = false;
    QString pendingPath_;

    std::vector<QString> history_;
    QString currentPath_;

    double position_ = 0.0;
    double duration_ = 0.0;
    QString title_;
    QString subtitle_;
    QStringList badges_;
    QString hwdec_;
    QVariantList audioTracks_;
    QVariantList subtitleTracks_;
    double subtitleDelay_ = 0.0;
    double volume_ = 1.0;
    bool overlayVisible_ = true;
    bool wasPlaying_ = false;
    QString error_;
    QVariantList continueWatching_;

    // The Up next list, and what is known about the videos in it (kept between runs for online videos, so
    // "continue watching" can show a title and a picture for them).
    struct VideoMeta {
        QString title, channel, thumb;
        double durationSeconds = 0.0;
    };
    QString pickNext(const QString& finishedPath);
    void rememberMeta(const QString& key, const VideoMeta& meta);
    void loadMeta();
    void saveMeta() const;
    lyric::core::VideoQueueEntry entryFromItem(const QVariantMap& item);
    static QVariantMap mapFromEntry(const lyric::core::VideoQueueEntry& e);
    lyric::core::VideoQueue queue_;
    QHash<QString, VideoMeta> meta_;
    QString metaFile_;
    QString thumb_;
    SuggestionsProvider suggestionsProvider_;
    QVariantList suggestions_;
    std::vector<lyric::core::VideoQueueEntry> suggestionEntries_;
    bool autoplay_ = true;
    bool lastStartAutomatic_ = false;
    int tickCount_ = 0;

    std::function<QString(const QString&)> nextProvider_;
    std::function<QString(const QString&)> subtitleProvider_;
    StreamResolver streamResolver_;
    quint64 openSerial_ = 0;   // changes with every video chosen, so a late answer for an earlier one is ignored
};

} // namespace lyric::ui
