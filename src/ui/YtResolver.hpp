#pragma once

#include "YtDlp.hpp"
#include "YtWorker.hpp"

#include "Lyric/core/HttpInputStream.hpp"
#include "Lyric/core/IInputStream.hpp"

#include <QString>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>

namespace lyric::ui {

/// What it takes to read one YouTube video's audio over HTTP.
struct ResolvedStream {
    QString url;
    QList<QPair<QString, QString>> headers;
    QString userAgent;
    QString ext;           ///< "webm", "m4a" ...
    QString codec;         ///< "opus", "mp4a.40.2" ...
    double bitrateKbps = 0;
    qint64 length = -1;    ///< bytes, if the extractor reports it
    double durationSeconds = 0;
    QString title, artist, album, uploader, thumbnail;
};

/// Finds the best audio stream of a video, remembers the answer, and gets songs ready before they are asked for.
/// Thread-safe: the player's decode thread calls it, and so do the background look-aheads; two asks for
/// the same video share one look-up.
///
/// How a song is found, fastest first:
///   1. the memory / saved list of addresses (an address is good for hours; its own `expire=` says how long);
///   2. the helper programs that keep yt-dlp loaded (`YtWorkerPool`): about a second;
///   3. running yt-dlp from scratch (the old way): several seconds, but needs nothing extra.
///
/// How a song is started fast: `warm` looks it up, connects, and keeps the first piece of the song in
/// memory, so playing it later needs no network at all.
class YtResolver {
public:
    explicit YtResolver(std::shared_ptr<const YtDlp> ytdlp) : ytdlp_(std::move(ytdlp)) {}
    ~YtResolver();

    /// Blocks until the answer is known (cached, or a second or a few). On failure returns nullopt and fills `error`.
    std::optional<ResolvedStream> resolve(const QString& videoId, QString* error = nullptr);

    /// True if the answer for `videoId` is already known (so playing it needs no waiting).
    bool isReady(const QString& videoId) const;

    /// Looks the song up, connects to it and loads its first piece, then keeps it for a few minutes.
    /// Blocks (call it from a background thread). Does nothing if the song is already warm.
    void warm(const QString& videoId);
    /// True if a warm connection is waiting for this song.
    bool isWarm(const QString& videoId) const;

    /// Reads a resolved stream out of yt-dlp's JSON (public so it can be tested without a network).
    static std::optional<ResolvedStream> parseResolved(const QJsonObject& info, QString* error = nullptr);

    /// The "yt://<id>" address of a video.
    static QString uriFor(const QString& videoId) { return QStringLiteral("yt://") + videoId; }
    static QString idFromUri(const QString& uri);

    /// The registry factory body: resolves and opens the HTTP stream (nullptr on failure).
    std::unique_ptr<lyric::core::IInputStream> open(const std::string& uri);

    /// The last reason a stream could not be opened (for a message in the UI).
    QString lastError() const;
    void forget(const QString& videoId);

    /// Called (from any thread) with a line about what took how long: "lookup 1.2 s (helper)", ...
    void setLogger(std::function<void(const QString&)> logger);

    /// A file where addresses are kept between runs (loaded now, saved after each new look-up).
    void setCacheFile(const QString& path);

    /// The yt-dlp helper programs. `startWorkers` loads them in the background (call when the app starts
    /// and is online); `setWorkersEnabled(false)` makes every look-up run yt-dlp from scratch (tests).
    void startWorkers();
    void restartWorkers();
    void setWorkersEnabled(bool on) { workersEnabled_ = on; }
    YtWorkerPool* workers() const { return workers_.get(); }

    /// Asks yt-dlp for a client that needs no player script first (off by default: on many setups it fails
    /// and only adds a wasted try).
    void setQuickAttempt(bool on) { quick_ = on; }

    /// Seconds a link without an `expire=` is trusted. Public for tests.
    static constexpr int kKeepSeconds = 2 * 60 * 60;

private:
    struct Inflight {
        std::mutex mutex;
        std::condition_variable done;
        bool finished = false;
        std::optional<ResolvedStream> result;
        QString error;
    };
    struct Entry {
        ResolvedStream stream;
        qint64 resolvedAt = 0;  // seconds since 1970
    };
    struct WarmEntry {
        std::unique_ptr<lyric::core::HttpInputStream> stream;
        std::chrono::steady_clock::time_point when;
    };

    std::optional<ResolvedStream> lookup(const QString& videoId, QString* error, QString* via);
    std::unique_ptr<lyric::core::HttpInputStream> openStream(const ResolvedStream& stream, const QString& id, QString* error) const;
    std::unique_ptr<lyric::core::HttpInputStream> takeWarm(const QString& id);
    bool usable(const Entry& entry) const;
    void saveCache();
    void log(const QString& line) const;

    std::shared_ptr<const YtDlp> ytdlp_;
    std::unique_ptr<YtWorkerPool> workers_;
    mutable std::mutex mutex_;
    std::map<QString, Entry> cache_;
    std::map<QString, std::shared_ptr<Inflight>> inflight_;
    std::map<QString, WarmEntry> warm_;
    QString lastError_;
    QString cacheFile_;
    std::mutex saveMutex_;
    std::function<void(const QString&)> logger_;
    bool quick_ = false;
    std::atomic<bool> workersEnabled_{true};
};

} // namespace lyric::ui
