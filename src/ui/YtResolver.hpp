#pragma once

#include "YtDlp.hpp"

#include "Lyric/core/IInputStream.hpp"

#include <QString>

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

/// Finds the best audio stream of a video with `yt-dlp -J`, remembering the answer for a while
/// (the links stay valid for hours). Thread-safe: the player's decode thread calls it, and so do
/// the background look-aheads that prepare the next songs; two asks for the same video share one
/// run of yt-dlp.
///
/// Speed: the first attempt asks yt-dlp for a client that needs no player-script download (about
/// half the time); if that fails for any reason other than the network, the normal way is tried.
class YtResolver {
public:
    explicit YtResolver(std::shared_ptr<const YtDlp> ytdlp) : ytdlp_(std::move(ytdlp)) {}

    /// Blocks until the answer is known (cached, or a few seconds). On failure returns nullopt and fills `error`.
    std::optional<ResolvedStream> resolve(const QString& videoId, QString* error = nullptr);

    /// True if the answer for `videoId` is already known (so playing it needs no waiting).
    bool isReady(const QString& videoId) const;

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

    /// Called (from any thread) with a line about what took how long: "lookup 1.2 s (quick)", ...
    void setLogger(std::function<void(const QString&)> logger);

    /// Turns the quick first attempt off (for tests of the normal path).
    void setQuickAttempt(bool on) { quick_ = on; }

    /// Seconds a resolved link is kept. Public for tests.
    static constexpr int kKeepSeconds = 2 * 60 * 60;

private:
    struct Inflight {
        std::mutex mutex;
        std::condition_variable done;
        bool finished = false;
        std::optional<ResolvedStream> result;
        QString error;
    };
    std::optional<ResolvedStream> lookup(const QString& videoId, QString* error, bool* usedQuick);
    void log(const QString& line) const;

    std::shared_ptr<const YtDlp> ytdlp_;
    mutable std::mutex mutex_;
    struct Entry {
        ResolvedStream stream;
        std::chrono::steady_clock::time_point when;
    };
    std::map<QString, Entry> cache_;
    std::map<QString, std::shared_ptr<Inflight>> inflight_;
    QString lastError_;
    std::function<void(const QString&)> logger_;
    bool quick_ = true;
};

} // namespace lyric::ui
