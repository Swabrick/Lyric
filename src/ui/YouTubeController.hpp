#pragma once

#include "RecordListModel.hpp"
#include "YtDlp.hpp"
#include "YtFeed.hpp"
#include "YtResolver.hpp"

#include "Lyric/core/DiscoverPlanner.hpp"

#include "Lyric/core/SettingsStore.hpp"

#include <QNetworkAccessManager>
#include <QObject>
#include <QPointer>
#include <QHash>
#include <QMultiHash>
#include <optional>
#include <QSet>
#include <QThreadPool>
#include <QTimer>
#include <QVariantList>

#include <functional>
#include <memory>

namespace lyric::ui {

class PlayerController;
class PulseController;
class LibraryController;
class SeriesController;

/// What to download and how.
struct DownloadRequest {
    QString kind = QStringLiteral("audio");   ///< "audio" or "video"
    QString format = QStringLiteral("opus");  ///< audio: opus m4a mp3 flac wav vorbis aac alac
    QString quality = QStringLiteral("best"); ///< audio bit rate for lossy formats: best 320 256 192 128
    int height = 0;                            ///< video: tallest picture wanted (0 = best)
    QString container = QStringLiteral("mkv"); ///< video: mkv mp4 webm
};

/// Discover: a YouTube-style home (music and general shelves), search, streaming playback through
/// the "yt://" address, and downloads. All the talking to YouTube is done by YouTube's feed
/// endpoints (shelves) and the yt-dlp program (streams, search, files).
class YouTubeController : public QObject {
    Q_OBJECT

    // ---- The feed ----
    Q_PROPERTY(QVariantList forYou READ forYou NOTIFY feedChanged)    // music and YouTube shelves woven 60/40
    Q_PROPERTY(QVariantList musicShelves READ musicShelves NOTIFY feedChanged)
    Q_PROPERTY(QVariantList youtubeShelves READ youtubeShelves NOTIFY feedChanged)
    Q_PROPERTY(bool loading READ loading NOTIFY loadingChanged)
    Q_PROPERTY(bool canLoadMore READ canLoadMore NOTIFY feedChanged)
    Q_PROPERTY(QString status READ status NOTIFY statusChanged)       // "" when all is well
    Q_PROPERTY(bool online READ online NOTIFY statusChanged)
    Q_PROPERTY(bool fromCache READ fromCache NOTIFY statusChanged)    // the feed shown is the saved one

    // ---- Search ----
    Q_PROPERTY(QString searchQuery READ searchQuery NOTIFY searchChanged)
    Q_PROPERTY(QVariantList searchResults READ searchResults NOTIFY searchChanged)
    Q_PROPERTY(bool searching READ searching NOTIFY searchChanged)
    /// What the search box looks for: "music" (songs, audio only) or "video" (YouTube videos).
    Q_PROPERTY(QString searchMode READ searchMode WRITE setSearchMode NOTIFY searchChanged)

    /// What was last chosen in the search box (newest first, at most 8): shown when the box is focused and empty.
    Q_PROPERTY(QVariantList recentSearches READ recentSearches NOTIFY recentSearchesChanged)

    // ---- An opened album / playlist / artist ----
    Q_PROPERTY(bool collectionOpen READ collectionOpen NOTIFY collectionChanged)
    Q_PROPERTY(QString collectionTitle READ collectionTitle NOTIFY collectionChanged)
    Q_PROPERTY(QString collectionSubtitle READ collectionSubtitle NOTIFY collectionChanged)
    Q_PROPERTY(QString collectionThumb READ collectionThumb NOTIFY collectionChanged)
    Q_PROPERTY(QVariantList collectionItems READ collectionItems NOTIFY collectionChanged)
    Q_PROPERTY(bool collectionLoading READ collectionLoading NOTIFY collectionChanged)

    // ---- Downloads ----
    Q_PROPERTY(lyric::ui::RecordListModel* downloads READ downloads CONSTANT)
    Q_PROPERTY(int activeDownloads READ activeDownloads NOTIFY downloadsChanged)
    Q_PROPERTY(QString downloadFolder READ downloadFolder WRITE setDownloadFolder NOTIFY toolsChanged)

    // ---- The yt-dlp / ffmpeg programs ----
    Q_PROPERTY(bool extractorFound READ extractorFound NOTIFY toolsChanged)
    Q_PROPERTY(QString extractorPath READ extractorPath WRITE setExtractorPath NOTIFY toolsChanged)
    Q_PROPERTY(QString extractorVersion READ extractorVersion NOTIFY toolsChanged)
    Q_PROPERTY(bool ffmpegFound READ ffmpegFound NOTIFY toolsChanged)
    Q_PROPERTY(QString ffmpegPath READ ffmpegPath WRITE setFfmpegPath NOTIFY toolsChanged)
    Q_PROPERTY(QString cookiesBrowser READ cookiesBrowser WRITE setCookiesBrowser NOTIFY toolsChanged)
    Q_PROPERTY(QString toolStatus READ toolStatus NOTIFY toolsChanged)  // progress of an install / update
    Q_PROPERTY(QString helperStatus READ helperStatus NOTIFY toolsChanged)  // the yt-dlp helper that keeps look-ups fast
    Q_PROPERTY(bool helperReady READ helperReady NOTIFY toolsChanged)
    Q_PROPERTY(bool toolBusy READ toolBusy NOTIFY toolsChanged)
    Q_PROPERTY(bool httpsStreaming READ httpsStreaming CONSTANT)  // can this FFmpeg fetch https?

    // ---- Online listening ----
    Q_PROPERTY(bool onlineAutoplay READ onlineAutoplay WRITE setOnlineAutoplay NOTIFY toolsChanged)  // keep playing similar songs
    Q_PROPERTY(bool skipNonMusic READ skipNonMusic WRITE setSkipNonMusic NOTIFY toolsChanged)  // leave out spoken intros, sponsor reads ...
    Q_PROPERTY(QStringList streamLog READ streamLog NOTIFY streamLogChanged)  // what took how long, newest last
    Q_PROPERTY(QString diagnosticReport READ diagnosticReport NOTIFY diagnosticsChanged)
    Q_PROPERTY(bool diagnosing READ diagnosing NOTIFY diagnosticsChanged)

public:
    YouTubeController(PlayerController* player, LibraryController* library, SeriesController* series,
                      const QString& settingsFile, const QString& cacheDir, QObject* parent = nullptr);
    ~YouTubeController() override;

    QVariantList forYou() const { return forYou_; }
    /// Every video of the feed once, in feed order (YouTube's own shelves first): what the For you screen lists and
    /// what the video player suggests to watch next.
    Q_INVOKABLE QVariantList videoCandidates() const;
    QVariantList musicShelves() const { return musicShelves_; }
    QVariantList youtubeShelves() const { return youtubeShelves_; }
    bool loading() const { return pending_ > 0 || discoverPending_ > 0; }
    bool canLoadMore() const { return !musicContinuation_.isEmpty() && !loadingMore_; }
    QString status() const { return status_; }
    bool online() const { return online_; }
    bool fromCache() const { return fromCache_; }

    QString searchQuery() const { return searchQuery_; }
    QVariantList searchResults() const { return searchResults_; }
    bool searching() const { return searching_; }
    QVariantList recentSearches() const { return recentSearches_; }
    QString searchMode() const { return searchMode_; }
    void setSearchMode(const QString& mode);

    bool collectionOpen() const { return collectionOpen_; }
    QString collectionTitle() const { return collectionTitle_; }
    QString collectionSubtitle() const { return collectionSubtitle_; }
    QString collectionThumb() const { return collectionThumb_; }
    QVariantList collectionItems() const { return collectionItems_; }
    bool collectionLoading() const { return collectionLoading_; }

    RecordListModel* downloads() const { return downloads_; }
    int activeDownloads() const;
    QString downloadFolder() const;
    void setDownloadFolder(const QString& folder);

    bool extractorFound() const { return ytdlp_.available(); }
    QString extractorPath() const { return ytdlp_.executable(); }
    void setExtractorPath(const QString& path);
    QString extractorVersion() const { return extractorVersion_; }
    bool ffmpegFound() const { return !ytdlp_.ffmpeg().isEmpty(); }
    QString ffmpegPath() const { return ytdlp_.ffmpeg(); }
    void setFfmpegPath(const QString& path);
    QString cookiesBrowser() const { return store_.getString("cookiesBrowser").c_str(); }
    void setCookiesBrowser(const QString& browser);
    QString toolStatus() const { return toolStatus_; }
    bool toolBusy() const { return toolBusy_; }
    bool httpsStreaming() const;

    bool onlineAutoplay() const { return store_.getBool("onlineAutoplay", true); }
    void setOnlineAutoplay(bool on);
    bool skipNonMusic() const { return store_.getBool("skipNonMusic", true); }
    void setSkipNonMusic(bool on);
    QStringList streamLog() const { return streamLog_; }
    QString helperStatus() const;
    bool helperReady() const;
    QString diagnosticReport() const { return diagnosticReport_; }
    bool diagnosing() const { return diagnosing_; }

    YtDlp& ytdlp() { return ytdlp_; }
    YtResolver& resolver() { return *resolver_; }
    /// The resolver, kept alive by whoever holds it (the decoder's stream registry does).
    std::shared_ptr<YtResolver> sharedResolver() const { return resolver_; }

    /// For tests: send the feed requests to another server (e.g. "http://127.0.0.1:8123").
    void setEndpointOverride(const QString& baseUrl) { endpointOverride_ = baseUrl; }
    /// For tests: the fallback shelves are searched with these queries.
    void setFallbackQueries(const QStringList& music, const QStringList& youtube) { fallbackMusic_ = music; fallbackYoutube_ = youtube; }

    /// The yt-dlp arguments for a download (public so they can be checked without downloading).
    static QStringList buildDownloadArgs(const QString& videoId, const DownloadRequest& request, const QString& outputDir,
                                         const QString& ffmpegPath);
    /// "Artist - Title" kind of file name part, safe for Windows.
    static QString downloadsRoot();  ///< <Music>/Lyric Downloads

public slots:
    // Feed
    void refresh();
    void loadMore();
    void saveFeedDiagnostics();
    /// The pointer rests on a song's card: get it ready to play (look it up, connect, load its first piece).
    void hint(const QString& videoId);
    /// A "mix" card: makes a playlist from the songs behind it and plays it.
    void playMix(const QVariantMap& item);

    // Search (the top box on the Discover screen)
    void search(const QString& query);
    void rememberSearch(const QVariantMap& item);   ///< the result that was chosen goes to the top of the recent list
    void forgetSearch(const QString& key);          ///< one entry (its videoId, browseId or playlistId) leaves the list
    void clearRecentSearches();

    // Play
    void play(const QVariantMap& item);                       ///< a song / video card
    void playList(const QVariantList& items, int startAt);    ///< a row, search results or an album
    void playNext(const QVariantMap& item);
    void addToQueue(const QVariantMap& item);

    // Albums, playlists, artists
    void openCollection(const QVariantMap& item);
    void closeCollection();

    // Downloads
    void download(const QVariantMap& item, const QVariantMap& options);
    void downloadAll(const QVariantList& items, const QVariantMap& options);
    void cancelDownload(int id);
    void retryDownload(int id);
    void removeDownload(int id);
    void clearFinishedDownloads();
    void openDownloadsFolder();
    void showInFolder(int id);

    // Programs
    void diagnose();             ///< checks the pieces online listening needs and reports in diagnosticReport
    void installExtractor();
    void updateExtractor();
    void checkTools();

signals:
    void feedChanged();
    void loadingChanged();
    void statusChanged();
    void searchChanged();
    void recentSearchesChanged();
    void collectionChanged();
    void downloadsChanged();
    void toolsChanged();
    void streamLogChanged();
    void diagnosticsChanged();
    void message(const QString& text);
    void downloadFinished(const QString& title, const QString& path);

private:
    struct Job {
        int id = 0;
        QString videoId, title, artist, thumb;
        DownloadRequest request;
        QString state = QStringLiteral("queued");  // queued running converting done failed canceled
        double progress = 0;
        double speed = 0;
        double eta = 0;
        QString path, error;
        int stream = 0;      // which download of the job (video then audio) is running
        int streamCount = 1;
        QString stderrText;
        QProcess* process = nullptr;
    };

    // feed
    void startFeedRequest(bool music);
    void finishFeedRequest(bool music, const FeedPage& page, bool ok);
    void runFallback(bool music);
    void finishAll();
    void rebuildFeed();
    void loadCachedFeed();
    void saveCachedFeed();
    QVariantList sectionsToVariant(const QList<FeedSection>& sections) const;
    void setStatus(const QString& text, bool online);
    QNetworkReply* post(const QString& host, const QByteArray& body, const QString& path, const QString& clientName,
                        const QString& clientVersion);

    // flat lists through yt-dlp
    void runFlat(const QString& target, int count, const QString& kind, std::function<void(QList<FeedItem>, QString error)> done);
    void pumpFlatQueue();
    struct FlatTask {
        QString target;
        int count;
        QString kind;
        std::function<void(QList<FeedItem>, QString)> done;
        bool noHelper = false;  ///< run yt-dlp itself (the helpers could not do it)
    };

    // online listening
    void extendRadio(const QString& lastAddress);
public:
    /// Lyric Pulse chooses what the online radio plays and keeps Discover free of repeated recordings.
    void setPulse(PulseController* pulse) { pulse_ = pulse; }
    /// "Not interested in this artist" was chosen: shows the feed again without them.
    Q_INVOKABLE void hideArtist(const QVariantMap& item) { Q_UNUSED(item); rebuildFeed(); }
    /// Starts looking a video's picture and sound streams up now (called when the pointer rests on a video card),
    /// so that by the time it is clicked the answer is usually there and the video starts at once.
    Q_INVOKABLE void warmVideo(const QString& videoId);
    using StreamsDone = std::function<void(bool ok, QString video, QString audio, QString userAgent)>;
    /// The direct picture and sound streams of a YouTube address (instant when `warmVideo` got there first).
    /// `ok` is false when they could not be found; the caller then lets the video player look the address up itself.
    void resolveVideoStreams(const QString& url, StreamsDone done);

private:
    /// Looks up the non-music stretches (spoken intros, sponsor reads, end cards) of an online song, once,
    /// and tells the player, which then leaves them out. `knownSeconds` is the length the feed gave (0: unknown).
    void fetchSkipSegments(const QString& videoId, double knownSeconds);
    QSet<QString> skipRequested_;
    PulseController* pulse_ = nullptr;
    QHash<QString, FeedItem> seedItems_;   // the songs played from a list (by video id): what a radio is "more like"

    struct StreamSet {
        QString video;
        QString audio;
        QString userAgent;
        qint64 expiresAt = 0;   // seconds since the epoch
    };
    QHash<QString, StreamSet> streams_;            // by video id (GUI thread only)
    QSet<QString> streamsPending_;
    QMultiHash<QString, StreamsDone> streamWaiters_;
    void requestStreams(const QString& videoId);
    void finishStreams(const QString& videoId, const std::optional<QJsonObject>& info);
    void prefetch(const QStringList& videoIds);
    void prewarmFeed();

    // Discover: the shelves planned from what you listen to (see core::planDiscover), filled by searches.
    void buildDiscover();
    void runPlan(const lyric::core::SectionPlan& plan, std::function<void(QVariantMap)> done);
    void searchOnline(const QString& query, int maxItems, std::function<void(QList<FeedItem>)> done);
    /// The search box's search. "music": songs only (the service's song filter, then anything that is not a
    /// plain video); "video": youtube.com videos. Falls back to yt-dlp when the service gives nothing readable.
    void searchMedia(const QString& query, const QString& mode, int maxItems, std::function<void(QList<FeedItem>)> done);
    QString searchKey(const QString& query) const;
    void loadDiscoverMemory();
    void saveDiscoverMemory();
    QVariantList pickForShelf(const QList<FeedItem>& items, const lyric::core::SectionPlan& plan) const;
    void refreshHelpers(bool restart);
    void appendLog(const QString& line);
    QStringList sessionIdsAfter(const QString& videoId, int count) const;
    QStringList sessionIds_;                    // the videos of the online list, in order
    QSet<QString> sessionSeen_;                 // every video already in this online list
    QHash<QString, QString> sessionQuery_;      // videoId -> "artist title", a seed when the radio is empty
    bool radioBusy_ = false;
    QSet<QString> radioFallbackAttempted_;
    QHash<QString, int> sessionArtistCounts_;
    QHash<QString, QString> sessionArtist_;
    QStringList streamLog_;
    QSet<QString> hinted_;
    QVariantList discoverShelves_;
    int discoverPending_ = 0;
    quint64 discoverSerial_ = 0;
    QStringList seenIds_, seenQueries_;   // what recent refreshes showed and asked for, so the next one is different
    QHash<QString, QPair<qint64, QList<FeedItem>>> searchCache_;
    QThreadPool flatPool_;
    bool helperAllowed_ = true;
    bool helperWatched_ = false;
    QString diagnosticReport_;
    bool diagnosing_ = false;
    QThreadPool prefetchPool_;

    // playback
    QHash<QString, QString> thumbFor_;  // "yt://<id>" -> picture address
    QVariantMap describe(const QVariantMap& item);
    void fetchCover(const QString& address, const QString& thumbUrl);
    QString coverFilePath(const QString& thumbUrl) const;
    void watchForFailure(const QString& address);
    static double parseDuration(const QString& text);

    // downloads
    int addJob(const QVariantMap& item, const DownloadRequest& request);
    DownloadRequest requestFrom(const QVariantMap& options) const;
    void pumpDownloads();
    void startJob(Job& job);
    void onJobOutput(int id);
    void onJobFinished(int id, int exitCode, QProcess::ExitStatus status);
    void publishDownloads();
    Job* findJob(int id);
    void ensureLibraryFolders();

    // tools
    void queryVersion();
    void startToolDownload(const QString& url, const QString& destination);
    QString expectedExeName() const;

    PlayerController* player_;
    LibraryController* library_;
    SeriesController* series_;
    lyric::core::SettingsStore store_;
    QString cacheDir_;
    std::shared_ptr<YtDlp> ytdlpShared_ = std::make_shared<YtDlp>();
    YtDlp& ytdlp_ = *ytdlpShared_;
    std::shared_ptr<YtResolver> resolver_;
    QNetworkAccessManager network_;
    QString endpointOverride_;

    // feed state
    int pending_ = 0;
    bool loadingMore_ = false;
    bool online_ = true;
    bool fromCache_ = false;
    QString status_;
    QList<FeedSection> musicSections_, youtubeSections_;
    QVariantList forYou_, musicShelves_, youtubeShelves_;
    QString musicContinuation_;
    QByteArray lastMusicRaw_, lastYoutubeRaw_;
    QStringList fallbackMusic_, fallbackYoutube_;
    bool musicOk_ = false, youtubeOk_ = false;

    // search
    QString searchQuery_;
    QString searchMode_ = QStringLiteral("music");
    QVariantList recentSearches_;
    void loadRecentSearches();
    void saveRecentSearches();
    QVariantList searchResults_;
    bool searching_ = false;
    QTimer searchTimer_;
    int searchSerial_ = 0;

    // collection
    bool collectionOpen_ = false, collectionLoading_ = false;
    QString collectionTitle_, collectionSubtitle_, collectionThumb_;
    QVariantList collectionItems_;
    int collectionSerial_ = 0;

    // flat-list queue (yt-dlp processes, three at a time)
    QList<FlatTask> flatQueue_;
    int flatRunning_ = 0;

    // downloads
    RecordListModel* downloads_;
    QList<Job> jobs_;
    int nextJobId_ = 1;
    QTimer publishTimer_;
    bool publishDirty_ = false;
    bool foldersEnsured_ = false;

    // tools
    QString extractorVersion_, toolStatus_;
    bool toolBusy_ = false;
};

} // namespace lyric::ui
