#include "YtResolver.hpp"

#include "Lyric/core/HttpInputStream.hpp"

#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonObject>
#include <QRegularExpression>

#include <iostream>

namespace lyric::ui {

namespace {

// One audio stream over plain HTTP(S); a "protocol" such as an HLS playlist cannot be read in pieces.
const char* const kAudioSelector = "bestaudio[protocol^=http]/bestaudio";

QString text(const QJsonObject& o, const char* key) {
    return o.value(QLatin1String(key)).toString();
}

} // namespace

QString YtResolver::idFromUri(const QString& uri) {
    return uri.startsWith(QLatin1String("yt://"), Qt::CaseInsensitive) ? uri.mid(5) : QString();
}

std::optional<ResolvedStream> YtResolver::parseResolved(const QJsonObject& info, QString* error) {
    ResolvedStream s;
    s.url = text(info, "url");
    if (s.url.isEmpty()) {
        // Merged selections keep their streams in requested_formats; take the audio one.
        for (const QJsonValue& v : info.value(QLatin1String("requested_formats")).toArray()) {
            const QJsonObject f = v.toObject();
            if (f.value(QLatin1String("vcodec")).toString() == QLatin1String("none") && !text(f, "url").isEmpty()) {
                return parseResolved([&] {
                    QJsonObject merged = info;
                    for (auto it = f.begin(); it != f.end(); ++it) merged.insert(it.key(), it.value());
                    merged.remove(QLatin1String("requested_formats"));
                    return merged;
                }(), error);
            }
        }
        if (error) *error = QObject::tr("YouTube gave no audio stream for this video.");
        return std::nullopt;
    }
    const QString protocol = text(info, "protocol");
    if (!protocol.isEmpty() && !protocol.startsWith(QLatin1String("http"))) {
        if (error) *error = QObject::tr("This video only has a stream type Lyric cannot play directly (%1).").arg(protocol);
        return std::nullopt;
    }
    s.ext = text(info, "ext");
    s.codec = text(info, "acodec");
    s.bitrateKbps = info.value(QLatin1String("abr")).toDouble(info.value(QLatin1String("tbr")).toDouble());
    if (info.contains(QLatin1String("filesize")) && !info.value(QLatin1String("filesize")).isNull()) {
        s.length = static_cast<qint64>(info.value(QLatin1String("filesize")).toDouble(-1));
    }
    s.durationSeconds = info.value(QLatin1String("duration")).toDouble();
    s.title = text(info, "track").isEmpty() ? text(info, "title") : text(info, "track");
    s.artist = text(info, "artist");
    if (s.artist.isEmpty()) {
        const QJsonArray artists = info.value(QLatin1String("artists")).toArray();
        QStringList names;
        for (const QJsonValue& a : artists) names << a.toString();
        s.artist = names.join(QStringLiteral(", "));
    }
    s.uploader = text(info, "channel").isEmpty() ? text(info, "uploader") : text(info, "channel");
    if (s.artist.isEmpty()) {
        s.artist = s.uploader;
        s.artist.remove(QRegularExpression(QStringLiteral(" - Topic$")));
    }
    s.album = text(info, "album");
    s.thumbnail = text(info, "thumbnail");

    const QJsonObject headers = info.value(QLatin1String("http_headers")).toObject();
    for (auto it = headers.begin(); it != headers.end(); ++it) {
        const QString key = it.key();
        if (key.compare(QLatin1String("User-Agent"), Qt::CaseInsensitive) == 0) {
            s.userAgent = it.value().toString();
        } else if (key.compare(QLatin1String("Accept-Encoding"), Qt::CaseInsensitive) != 0 &&
                   key.compare(QLatin1String("Range"), Qt::CaseInsensitive) != 0 &&
                   key.compare(QLatin1String("Host"), Qt::CaseInsensitive) != 0) {
            s.headers.append({key, it.value().toString()});
        }
    }
    return s;
}

bool YtResolver::isReady(const QString& videoId) const {
    std::lock_guard<std::mutex> lock(mutex_);
    const auto it = cache_.find(videoId);
    return it != cache_.end() && std::chrono::steady_clock::now() - it->second.when < std::chrono::seconds(kKeepSeconds);
}

void YtResolver::setLogger(std::function<void(const QString&)> logger) {
    std::lock_guard<std::mutex> lock(mutex_);
    logger_ = std::move(logger);
}

void YtResolver::log(const QString& line) const {
    std::function<void(const QString&)> logger;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        logger = logger_;
    }
    if (logger) logger(line);
}

std::optional<ResolvedStream> YtResolver::lookup(const QString& videoId, QString* error, bool* usedQuick) {
    const QString address = QStringLiteral("https://www.youtube.com/watch?v=") + videoId;
    auto attempt = [&](bool quick, QString* err) -> std::optional<ResolvedStream> {
        QStringList args = {QStringLiteral("--no-playlist"), QStringLiteral("-f"), QString::fromLatin1(kAudioSelector), QStringLiteral("-J")};
        if (quick) {
            // A client that hands out stream addresses without YouTube's player script: much less to fetch and run.
            args << QStringLiteral("--extractor-args") << QStringLiteral("youtube:player_client=android_vr");
        }
        args << address;
        const YtDlp::Result result = ytdlp_->runBlocking(args, 45000);
        if (!result.ok) {
            *err = result.error;
            return std::nullopt;
        }
        QString parseError;
        auto stream = parseResolved(result.json.object(), &parseError);
        if (!stream) *err = parseError;
        return stream;
    };
    QString quickError;
    if (quick_) {
        if (auto stream = attempt(true, &quickError)) {
            *usedQuick = true;
            return stream;
        }
        // Without the network a second try cannot help.
        if (quickError.contains(QLatin1String("Could not reach"))) {
            *error = quickError;
            return std::nullopt;
        }
    }
    *usedQuick = false;
    return attempt(false, error);
}

std::optional<ResolvedStream> YtResolver::resolve(const QString& videoId, QString* error) {
    if (videoId.isEmpty()) {
        if (error) *error = QObject::tr("No video was given.");
        return std::nullopt;
    }
    std::shared_ptr<Inflight> mine;
    std::shared_ptr<Inflight> theirs;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        const auto it = cache_.find(videoId);
        if (it != cache_.end() && std::chrono::steady_clock::now() - it->second.when < std::chrono::seconds(kKeepSeconds)) {
            return it->second.stream;
        }
        const auto running = inflight_.find(videoId);
        if (running != inflight_.end()) {
            theirs = running->second;  // someone is already asking YouTube: wait for their answer
        } else {
            mine = std::make_shared<Inflight>();
            inflight_[videoId] = mine;
        }
    }
    if (theirs) {
        std::unique_lock<std::mutex> lock(theirs->mutex);
        theirs->done.wait(lock, [&] { return theirs->finished; });
        if (!theirs->result && error) *error = theirs->error;
        return theirs->result;
    }

    QElapsedTimer timer;
    timer.start();
    QString lookupError;
    bool quick = false;
    std::optional<ResolvedStream> stream = lookup(videoId, &lookupError, &quick);
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (stream) {
            cache_[videoId] = Entry{*stream, std::chrono::steady_clock::now()};
            lastError_.clear();
        } else {
            lastError_ = lookupError;
        }
        inflight_.erase(videoId);
    }
    log(stream ? QStringLiteral("%1: looked up in %2 s (%3)").arg(videoId).arg(timer.elapsed() / 1000.0, 0, 'f', 1).arg(quick ? QStringLiteral("quick") : QStringLiteral("normal"))
               : QStringLiteral("%1: lookup failed after %2 s: %3").arg(videoId).arg(timer.elapsed() / 1000.0, 0, 'f', 1).arg(lookupError));
    {
        std::lock_guard<std::mutex> lock(mine->mutex);
        mine->result = stream;
        mine->error = lookupError;
        mine->finished = true;
    }
    mine->done.notify_all();
    if (!stream && error) *error = lookupError;
    return stream;
}

std::unique_ptr<lyric::core::IInputStream> YtResolver::open(const std::string& uri) {
    const QString id = idFromUri(QString::fromStdString(uri));
    QString error;
    const auto resolved = resolve(id, &error);
    if (!resolved) {
        std::cerr << "yt: " << error.toStdString() << "\n";
        return nullptr;
    }
    QElapsedTimer timer;
    timer.start();
    lyric::core::HttpInputStream::Options options;
    options.url = resolved->url.toStdString();
    options.userAgent = resolved->userAgent.toStdString();
    for (const auto& h : resolved->headers) {
        options.headers.emplace_back(h.first.toStdString(), h.second.toStdString());
    }
    options.length = resolved->length;
    options.firstChunkBytes = 256 * 1024;   // the song can start as soon as this much has arrived
    options.chunkBytes = 2 * 1024 * 1024;
    options.timeoutSeconds = 20;
    options.label = (id + QLatin1Char('.') + (resolved->ext.isEmpty() ? QStringLiteral("webm") : resolved->ext)).toStdString();
    std::string streamError;
    auto stream = lyric::core::HttpInputStream::open(options, &streamError);
    if (!stream) {
        // The link may have expired: forget it so the next try asks again.
        forget(id);
        const QString message = QObject::tr("Could not open the stream (%1).").arg(QString::fromStdString(streamError));
        std::cerr << "yt: " << message.toStdString() << "\n";
        {
            std::lock_guard<std::mutex> lock(mutex_);
            lastError_ = message;
        }
        log(QStringLiteral("%1: %2").arg(id, message));
    } else {
        log(QStringLiteral("%1: connected in %2 s (%3 %4 kbps)").arg(id).arg(timer.elapsed() / 1000.0, 0, 'f', 1).arg(resolved->codec).arg(static_cast<int>(resolved->bitrateKbps)));
    }
    return stream;
}

QString YtResolver::lastError() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return lastError_;
}

void YtResolver::forget(const QString& videoId) {
    std::lock_guard<std::mutex> lock(mutex_);
    cache_.erase(videoId);
}

} // namespace lyric::ui
