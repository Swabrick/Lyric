#pragma once

#include <QColor>
#include <QList>
#include <QObject>
#include <QString>
#include <QTimer>
#include <QUrl>
#include <QVariantList>

#include <functional>
#include <memory>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

#include "LyricsModel.hpp"
#include "QueueModel.hpp"

#include "Lyric/core/AudioEngine.hpp"
#include "Lyric/core/ContextDeck.hpp"
#include "Lyric/core/DiscoverPlanner.hpp"
#include "Lyric/core/ListeningLog.hpp"
#include "Lyric/core/PlayHistory.hpp"
#include "Lyric/core/QueueFeeder.hpp"
#include "Lyric/core/SkipRegions.hpp"
#include "Lyric/core/MediaMetadata.hpp"
#include "Lyric/core/TrackAnalysisCache.hpp"

namespace lyric::ui {

/// The one object the QML screens talk to. It owns the playback engine and
/// turns its state into properties, signals and models Qt Quick can bind to.
///
/// All of this runs on the GUI thread: a timer polls AudioEngine::snapshot()
/// (~60 Hz) and updates the properties that changed. The engine's own threads
/// are never touched from here except through its thread-safe methods.
class PlayerController : public QObject {
    Q_OBJECT

    // ---- Transport ----
    Q_PROPERTY(bool hasTrack READ hasTrack NOTIFY trackChanged)
    Q_PROPERTY(bool playing READ playing NOTIFY stateChanged)
    Q_PROPERTY(QString state READ state NOTIFY stateChanged)  // idle | playing | paused | finished
    Q_PROPERTY(double position READ position NOTIFY positionChanged)  // seconds
    Q_PROPERTY(double duration READ duration NOTIFY trackChanged)     // seconds, 0 if unknown
    Q_PROPERTY(double volume READ volume WRITE setVolume NOTIFY volumeChanged)  // 0..1

    // ---- The current track ----
    Q_PROPERTY(bool onlineMode READ onlineMode NOTIFY trackChanged)  // what is playing is a streamed list, kept apart from your library
    Q_PROPERTY(QString currentPath READ currentPath NOTIFY trackChanged)  // UTF-8 path of the playing file
    Q_PROPERTY(QString title READ title NOTIFY trackChanged)
    Q_PROPERTY(QString artist READ artist NOTIFY trackChanged)
    Q_PROPERTY(QString album READ album NOTIFY trackChanged)
    Q_PROPERTY(int year READ year NOTIFY trackChanged)
    Q_PROPERTY(QUrl coverUrl READ coverUrl NOTIFY trackChanged)  // empty if the track has no artwork

    // ---- Colours taken from the artwork (K-Means, largest swatch first) ----
    Q_PROPERTY(bool hasPalette READ hasPalette NOTIFY paletteChanged)
    Q_PROPERTY(QVariantList palette READ palette NOTIFY paletteChanged)
    Q_PROPERTY(QColor accent READ accent NOTIFY paletteChanged)  // the most vivid swatch

    // ---- Analysis shown in the "Now Playing" panel ----
    Q_PROPERTY(QString analysisState READ analysisState NOTIFY analysisChanged)  // none | pending | ready | failed
    Q_PROPERTY(int bpm READ bpm NOTIFY analysisChanged)            // 0 = no steady beat found
    Q_PROPERTY(QString keyName READ keyName NOTIFY analysisChanged)  // "F# minor", empty if unknown
    Q_PROPERTY(double energy READ energy NOTIFY analysisChanged)   // 0..10
    Q_PROPERTY(QString mood READ mood NOTIFY analysisChanged)      // "Energetic", "Chill" ... (empty until the song is analysed)
    Q_PROPERTY(QString genre READ genre NOTIFY analysisChanged)    // from the tag, or the shelf the song was found in

    // ---- Lyrics and queue ----
    Q_PROPERTY(lyric::ui::LyricsModel* lyrics READ lyrics CONSTANT)
    Q_PROPERTY(int lyricIndex READ lyricIndex NOTIFY lyricIndexChanged)  // -1 = none highlighted
    Q_PROPERTY(lyric::ui::QueueModel* queue READ queue CONSTANT)

    // ---- Play modes ----
    Q_PROPERTY(bool shuffle READ shuffle WRITE setShuffle NOTIFY shuffleChanged)
    Q_PROPERTY(QString repeat READ repeat WRITE setRepeat NOTIFY repeatChanged)  // off | all | one
    Q_PROPERTY(bool autoplay READ autoplay WRITE setAutoplay NOTIFY autoplayChanged)
    Q_PROPERTY(QString contextKey READ contextKey NOTIFY deckChanged)
    Q_PROPERTY(QString deckSummary READ deckSummary NOTIFY deckChanged)  // "12 of 480 left in this shuffle", or empty

    // ---- Something went wrong with the last request (empty when fine) ----
    Q_PROPERTY(QString notice READ notice NOTIFY noticeChanged)

public:
    /// `engine` is used as given (tests pass one wired to a fake sound device);
    /// null makes a real one. It is prepared here for `sampleRate`/`channels`.
    explicit PlayerController(std::unique_ptr<lyric::core::AudioEngine> engine = nullptr,
                              double sampleRate = 48000.0, int channels = 2, QObject* parent = nullptr);
    ~PlayerController() override;

    bool hasTrack() const { return !currentPath_.empty(); }
    bool playing() const { return state_ == QStringLiteral("playing"); }
    QString state() const { return state_; }
    double position() const { return position_; }
    double duration() const { return duration_; }
    double volume() const;
    void setVolume(double volume);

    QString currentPath() const;
    bool onlineMode() const { return feeder_ && feeder_->contextIsOnline(); }
    QString title() const { return title_; }
    QString artist() const { return artist_; }
    QString album() const { return album_; }
    int year() const { return year_; }
    QUrl coverUrl() const { return coverUrl_; }

    bool hasPalette() const { return !palette_.isEmpty(); }
    QVariantList palette() const { return palette_; }
    QColor accent() const { return accent_; }

    QString analysisState() const { return analysisState_; }
    int bpm() const { return bpm_; }
    QString keyName() const { return keyName_; }
    QString mood() const { return mood_; }
    QString genre() const { return genre_; }

    /// Where what you play is remembered between runs (Discover and the mixes follow it). Loads it now.
    void setHistoryFile(const QString& path);
    /// Saves the listening history now (it is also saved a little after each change, and on exit).
    void flushHistory();
    const lyric::core::ListeningLog& listening() const { return log_; }
    lyric::core::TasteSummary taste() const;
    /// What plays after a list ends (Autoplay): songs that go with the one just heard, when this is set.
    void setSimilarProvider(std::function<QStringList(const QString&)> provider) { similarProvider_ = std::move(provider); }
    /// A genre learned from where a song was found (a "Jazz" shelf); used when the song has no genre tag.
    void setGenreHint(const QString& address, const QString& genre);
    double energy() const { return energy_; }

    LyricsModel* lyrics() const { return lyrics_; }
    int lyricIndex() const { return lyricIndex_; }
    QueueModel* queue() const { return queue_; }
    QString notice() const { return notice_; }

    bool shuffle() const { return shuffle_; }
    void setShuffle(bool on);
    QString repeat() const;
    void setRepeat(const QString& mode);
    bool autoplay() const { return autoplay_; }
    void setAutoplay(bool on);
    QString contextKey() const;
    QString deckSummary() const { return deckSummary_; }

    /// Where the shuffle decks are kept (SQLite). Without it decks live in
    /// memory only. Call before anything is played.
    void setShuffleStore(const QString& dbPath);

    /// Supplies every library path, for autoplay and the whole-library deck.
    void setLibraryProvider(std::function<QStringList()> provider);

    /// How many tracks are kept queued: the audible one plus at least 15 waiting behind it, so the "Up Next"
    /// list always shows a full playlist and more is added on top of it as the list is played through.
    static constexpr std::size_t kLookahead = 16;

    /// Direct access for tests and for wiring other engine controls (EQ, ...).
    lyric::core::AudioEngine& engine() { return *engine_; }

    /// Keeps song analyses between runs (loudness, tempo, key, vocal and rhythm timelines), so a song heard once
    /// needs no analysis the next time. Call once at start-up.
    void setAnalysisStoreFile(const QString& file) { analysis_->setStoreFile(file.toStdString()); }

    /// The non-music stretches of songs (see AudioEngine::setSkipRegistry). Whoever finds them for a song
    /// (the online code, from SponsorBlock) records them here under the song's engine path.
    std::shared_ptr<lyric::core::SkipRegistry> skipRegistry() const { return skipRegistry_; }

    /// Records the stretches to leave out of the song at `address`, as seconds on its own timeline.
    void setSkipRegions(const QString& address, const std::vector<lyric::core::SkipRegion>& regions);

public slots:
    /// Plays these files (or every audio file inside these folders) now,
    /// replacing whatever was playing and queued.
    void playFiles(const QList<QUrl>& urls);
    /// Adds files/folders to the end of the queue (starts playing if idle).
    void enqueueFiles(const QList<QUrl>& urls);
    /// Plays exactly these files (library paths), first one now, replacing the queue.
    void playPaths(const QStringList& paths);
    /// Appends library paths to the queue (starts playing if idle).
    void enqueuePaths(const QStringList& paths);

    void togglePlay();
    void pause();
    void resume();
    void next();
    void previous();  ///< restarts the track if it has played a while, otherwise goes back
    void seek(double seconds);
    /// Row 0 of the queue is the playing track; a later row plays that track now.
    void playQueueRow(int row);
    void clearNotice();

    /// Plays `paths[startRow]` now and keeps feeding the queue from this
    /// context (an album, a playlist, the whole library...). `key` names the
    /// context so a shuffled deck is remembered per context. `shuffleMode`:
    /// -1 keeps the player's shuffle setting, 0 turns shuffle off, 1 turns it
    /// on. `startRow` -1 lets the player choose (the first track, or a draw).
    void playContext(const QString& key, const QStringList& paths, int startRow, int shuffleMode);

    /// Queue editing for the "Up Next" list (row 0 is the playing track).
    /// Only rows flagged `editable` can change; others are about to start.
    bool removeQueueRow(int row);
    bool moveQueueRow(int from, int to);
    /// Makes `path` the next track that can still be changed.
    void playNext(const QString& path);

    /// "Reset play history": the current shuffled context starts over.
    void resetShuffleHistory();

    /// The songs of context `key` changed (rescan, playlist edit): a shuffled
    /// deck gets the new songs in random unplayed slots, history untouched.
    void refreshContext(const QString& key, const QStringList& paths);

    /// Runs one poll of the engine immediately (the timer does this ~60x/s).
    void refresh();

    /// Starts a list of streamed songs ("yt://<id>") as its own context: in order, never mixed with
    /// your library, and extended with appendOnline() while it plays.
    void playOnline(const QStringList& addresses);
    /// Adds more streamed songs to the end of the online list that is playing (ignored otherwise).
    void appendOnline(const QStringList& addresses);

    /// What a streamed address ("yt://<id>") is called and how long it plays: such a song has no
    /// file with tags, so the player is told. Call before queueing it.
    void describeExternalTrack(const QString& address, const QString& title, const QString& artist, const QString& album,
                               double durationSeconds);
    /// The picture for a streamed song (an image file on disk). If it is the song playing now,
    /// the cover and the colours taken from it update at once.
    void setExternalCover(const QString& address, const QString& imageFile);
    /// Remembers that a streamed song carries an "E" (explicit) tag.
    void markExplicit(const QString& address, bool isExplicit);
    bool allowExplicit() const { return allowExplicit_; }
    /// True if the song is the one playing or is among the songs already heard in this list.
    bool wasHeard(const QString& address) const;

    /// When off, explicit songs are skipped as the queue is filled (and a song chosen by hand says why it will not play).
    void setAllowExplicit(bool allow) { allowExplicit_ = allow; }

signals:
    /// A different track became audible. Used by the library to count plays.
    void trackStarted(const QString& path);
    /// A song stopped being the current one: how much of it was heard (0..1), and what is known about it. Lyric Pulse learns from this.
    void songLeft(const QString& path, const QString& title, const QString& artist, const QString& genre, double fraction, double bpm, double energy);
    void trackChanged();
    void stateChanged();
    void positionChanged();
    void volumeChanged();
    void paletteChanged();
    void analysisChanged();
    void lyricIndexChanged();
    void noticeChanged();
    void shuffleChanged();
    void repeatChanged();
    void autoplayChanged();
    /// The online list is about to run out; `lastAddress` is its final song, a good seed for "more like this".
    void onlineQueueLow(const QString& lastAddress);
    void deckChanged();
    /// A short message for a toast.
    void message(const QString& text);

private:
    struct Meta {
        QString title;
        QString artist;
        QString album;
        int year = 0;
        double durationSeconds = 0.0;
    };

    const Meta& metaFor(const std::string& path);
    bool toEnginePaths(const QList<QUrl>& urls, std::vector<std::string>& out);
    void onTrackChanged(const std::string& newPath);
    void syncQueue(const std::vector<std::string>& upcoming);
    void updatePalette(const QImage& cover);
    void pollAnalysis();
    void setState(const QString& state);
    void setNotice(const QString& text);
    void topUp();
    void rebuildQueue();
    void updateDeckSummary();
    void installFeeder(std::unique_ptr<lyric::core::ContextDeck> deck);
    int editableIndex(int row) const;

    std::unique_ptr<lyric::core::AudioEngine> engine_;
    std::unique_ptr<lyric::core::ContextDeck> deck_;
    std::unique_ptr<lyric::core::QueueFeeder> feeder_;
    std::function<QStringList()> libraryProvider_;
    std::function<QStringList(const QString&)> similarProvider_;
    bool shuffle_ = false;
    bool autoplay_ = false;
    QString onlineLowFor_;  // the last song we already asked for more after
    QString deckSummary_;
    std::shared_ptr<lyric::core::TrackAnalysisCache> analysis_;
    std::shared_ptr<lyric::core::SkipRegistry> skipRegistry_ = std::make_shared<lyric::core::SkipRegistry>();
    QTimer timer_;

    // Current track.
    std::string currentPath_;
    std::uint64_t serial_ = 0;
    QString state_ = QStringLiteral("idle");
    double position_ = 0.0;
    double duration_ = 0.0;
    QString title_, artist_, album_;
    int year_ = 0;
    QUrl coverUrl_;
    QVariantList palette_;
    QColor accent_;

    QString analysisState_ = QStringLiteral("none");
    QString mood_, genre_;
    lyric::core::ListeningLog log_{4000};
    std::size_t logIndex_ = static_cast<std::size_t>(-1);
    QString historyFile_;
    QTimer saveHistoryTimer_;
    std::unordered_map<std::string, std::string> genreHints_;
    int bpm_ = 0;
    QString keyName_;
    double energy_ = 0.0;
    int analysisTicks_ = 0;

    LyricsModel* lyrics_ = nullptr;
    int lyricIndex_ = -1;
    QueueModel* queue_ = nullptr;
    std::vector<std::string> shownUpcoming_;
    std::string shownCurrent_;
    bool queueShown_ = false;

    // Where "previous" goes. suppressHistoryPush_ stops the track we just
    // came back from being counted as a new step back.
    lyric::core::PlayHistory history_{500};
    void pushHistory(const std::string& path);  ///< a song left behind; never the same song twice in a row
    bool allowExplicit_ = true;
    std::set<std::string> explicitPaths_;
    int shownHistory_ = 0;  ///< how many played songs the queue list shows above the playing one
    std::size_t shownHistoryTotal_ = 0;
    bool suppressHistoryPush_ = false;

    std::unordered_map<std::string, Meta> metaCache_;
    QString notice_;
};

} // namespace lyric::ui
