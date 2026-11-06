#include "YtResolver.hpp"

#include "Lyric/core/HttpInputStream.hpp"
#include "Lyric/core/StreamLink.hpp"

#include <QDateTime>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>

#include <algorithm>
#include <iostream>

namespace lyric::ui {

namespace {

// One audio stream over plain HTTP(S); a "protocol" such as an HLS playlist cannot be read in pieces.
const char* const kAudioSelector = "bestaudio[protocol^=http]/bestaudio";

constexpr std::size_t kMaxSavedLinks = 150;
constexpr std::size_t kMaxWarm = 4;
constexpr int kWarmSeconds = 5 * 60;

QString text(const QJsonObject& o, const char* key) {
    return o.value(QLatin1String(key)).toString();
}

QJsonObject toJson(const QString& id, qint64 resolvedAt, const ResolvedStream& s) {
    QJsonArray headers;
    for (const auto& h : s.headers) headers.append(QJsonArray{h.first, h.second});
    return QJsonObject{{QStringLiteral("id"), id}, {QStringLiteral("at"), static_cast<double>(resolvedAt)}, {QStringLiteral("url"), s.url},
                       {QStringLiteral("headers"), headers}, {QStringLiteral("ua"), s.userAgent}, {QStringLiteral("ext"), s.ext},
                       {QStringLiteral("codec"), s.codec}, {QStringLiteral("kbps"), s.bitrateKbps}, {QStringLiteral("len"), static_cast<double>(s.length)},
                       {QStringLiteral("dur"), s.durationSeconds}, {QStringLiteral("title"), s.title}, {QStringLiteral("artist"), s.artist},
                       {QStringLiteral("album"), s.album}, {QStringLiteral("uploader"), s.uploader}, {QStringLiteral("thumb"), s.thumbnail}};
}

ResolvedStream fromJson(const QJsonObject& o) {
    ResolvedStream s;
    s.url = text(o, "url");
    for (const QJsonValue& v : o.value(QLatin1String("headers")).toArray()) {
        const QJsonArray pair = v.toArray();
        if (pair.size() == 2) s.headers.append({pair[0].toString(), pair[1].toString()});
    }
    s.userAgent = text(o, "ua");
    s.ext = text(o, "ext");
    s.codec = text(o, "codec");
    s.bitrateKbps = o.value(QLatin1String("kbps")).toDouble();
    s.length = static_cast<qint64>(o.value(QLatin1String("len")).toDouble(-1));
    s.durationSeconds = o.value(QLatin1String("dur")).toDouble();
    s.title = text(o, "title");
    s.artist = text(o, "artist");
    s.album = text(o, "album");
    s.uploader = text(o, "uploader");
    s.thumbnail = text(o, "thumb");
    return s;
}

} // namespace

YtResolver::~YtResolver() = default;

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
        if (error) *error = QObject::tr("The service gave no audio stream for this video.");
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
    if (s.length <= 0) {
        // YouTube's own address says how big the file is (clen=), which saves asking the server.
        if (const auto clen = lyric::core::streamlink::contentLength(s.url.toStdString())) {
            s.length = static_cast<qint64>(*clen);
        }
    }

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

bool YtResolver::usable(const Entry& entry) const {
    return lyric::core::streamlink::stillUsable(entry.stream.url.toStdString(), entry.resolvedAt, QDateTime::currentSecsSinceEpoch());
}

bool YtResolver::isReady(const QString& videoId) const {
    std::lock_guard<std::mutex> lock(mutex_);
    const auto it = cache_.find(videoId);
    return it != cache_.end() && usable(it->second);
}

bool YtResolver::isWarm(const QString& videoId) const {
    std::lock_guard<std::mutex> lock(mutex_);
    const auto it = warm_.find(videoId);
    return it != warm_.end() && std::chrono::steady_clock::now() - it->second.when < std::chrono::seconds(kWarmSeconds);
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

void YtResolver::setCacheFile(const QString& path) {
    QFile file(path);
    std::lock_guard<std::mutex> lock(mutex_);
    cacheFile_ = path;
    if (!file.open(QIODevice::ReadOnly)) {
        return;
    }
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
    for (const QJsonValue& v : doc.array()) {
        const QJsonObject o = v.toObject();
        const QString id = text(o, "id");
        Entry entry{fromJson(o), static_cast<qint64>(o.value(QLatin1String("at")).toDouble())};
        if (!id.isEmpty() && !entry.stream.url.isEmpty() && usable(entry)) {
            cache_[id] = std::move(entry);
        }
    }
}

void YtResolver::saveCache() {
    QJsonArray array;
    QString path;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        path = cacheFile_;
        if (path.isEmpty()) return;
        // The newest links, and only those still good.
        std::vector<std::pair<qint64, QString>> order;
        for (const auto& [id, entry] : cache_) {
            if (usable(entry)) order.emplace_back(entry.resolvedAt, id);
        }
        std::sort(order.rbegin(), order.rend());
        if (order.size() > kMaxSavedLinks) order.resize(kMaxSavedLinks);
        for (const auto& [at, id] : order) array.append(toJson(id, at, cache_.at(id).stream));
    }
    std::lock_guard<std::mutex> guard(saveMutex_);
    QSaveFile file(path);
    if (file.open(QIODevice::WriteOnly)) {
        file.write(QJsonDocument(array).toJson(QJsonDocument::Compact));
        file.commit();
    }
}

void YtResolver::startWorkers() {
    if (!workersEnabled_.load()) return;
    if (!workers_) workers_ = std::make_unique<YtWorkerPool>(ytdlp_, 2);
    workers_->start();
}

void YtResolver::restartWorkers() {
    if (!workersEnabled_.load()) return;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!workers_) workers_ = std::make_unique<YtWorkerPool>(ytdlp_, 2);
    }
    workers_->restart();
}

std::optional<ResolvedStream> YtResolver::lookup(const QString& videoId, QString* error, QString* via) {
    // 1. The helpers that keep yt-dlp loaded.
    if (workersEnabled_.load()) {
        if (!workers_) {
            std::lock_guard<std::mutex> lock(mutex_);
            if (!workers_) workers_ = std::make_unique<YtWorkerPool>(ytdlp_, 2);
        }
        if (ytdlp_->available()) {
            bool workerFailed = false;
            QString helperError;
            const auto info = workers_->resolve(videoId, 45000, &helperError, &workerFailed);
            if (info) {
                QString parseError;
                if (auto stream = parseResolved(*info, &parseError)) {
                    *via = QStringLiteral("helper");
                    return stream;
                }
                *via = QStringLiteral("helper");
                *error = parseError;
                return std::nullopt;
            }
            if (!workerFailed) {
                *via = QStringLiteral("helper");
                *error = YtDlp::friendlyError(helperError, helperError);
                return std::nullopt;  // YouTube itself said no: another way will not change that
            }
        }
    }

    // 2. yt-dlp from scratch.
    *via = QStringLiteral("yt-dlp");
    const QString address = QStringLiteral("https://www.youtube.com/watch?v=") + videoId;
    auto attempt = [&](bool quick, QString* err) -> std::optional<ResolvedStream> {
        QStringList args = {QStringLiteral("--no-playlist"), QStringLiteral("-f"), QString::fromLatin1(kAudioSelector), QStringLiteral("-J")};
        if (quick) {
            // A client that hands out stream addresses without YouTube's player script.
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
    if (quick_) {
        QString quickError;
        if (auto stream = attempt(true, &quickError)) {
            *via = QStringLiteral("yt-dlp quick");
            return stream;
        }
        if (quickError.contains(QLatin1String("Could not reach"))) {
            *error = quickError;
            return std::nullopt;
        }
    }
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
        if (it != cache_.end() && usable(it->second)) {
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
    QString via;
    std::optional<ResolvedStream> stream = lookup(videoId, &lookupError, &via);
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (stream) {
            cache_[videoId] = Entry{*stream, QDateTime::currentSecsSinceEpoch()};
            lastError_.clear();
        } else {
            lastError_ = lookupError;
        }
        inflight_.erase(videoId);
    }
    if (stream) saveCache();
    log(stream ? QStringLiteral("%1: looked up in %2 s (%3)").arg(videoId).arg(timer.elapsed() / 1000.0, 0, 'f', 1).arg(via)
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

std::unique_ptr<lyric::core::HttpInputStream> YtResolver::openStream(const ResolvedStream& resolved, const QString& id, QString* error) const {
    lyric::core::HttpInputStream::Options options;
    options.url = resolved.url.toStdString();
    options.userAgent = resolved.userAgent.toStdString();
    for (const auto& h : resolved.headers) {
        options.headers.emplace_back(h.first.toStdString(), h.second.toStdString());
    }
    options.length = resolved.length;
    options.firstChunkBytes = 256 * 1024;   // the song can start as soon as this much has arrived
    options.chunkBytes = 2 * 1024 * 1024;
    options.timeoutSeconds = 20;
    options.label = (id + QLatin1Char('.') + (resolved.ext.isEmpty() ? QStringLiteral("webm") : resolved.ext)).toStdString();
    std::string streamError;
    auto stream = lyric::core::HttpInputStream::open(options, &streamError);
    if (!stream && error) *error = QString::fromStdString(streamError);
    return stream;
}

std::unique_ptr<lyric::core::HttpInputStream> YtResolver::takeWarm(const QString& id) {
    std::lock_guard<std::mutex> lock(mutex_);
    const auto it = warm_.find(id);
    if (it == warm_.end()) {
        return nullptr;
    }
    auto stream = std::move(it->second.stream);
    const bool fresh = std::chrono::steady_clock::now() - it->second.when < std::chrono::seconds(kWarmSeconds);
    warm_.erase(it);
    return fresh ? std::move(stream) : nullptr;
}

void YtResolver::warm(const QString& videoId) {
    if (videoId.isEmpty() || isWarm(videoId)) return;
    QElapsedTimer timer;
    timer.start();
    QString error;
    const auto resolved = resolve(videoId, &error);
    if (!resolved) return;
    QString openError;
    auto stream = openStream(*resolved, videoId, &openError);
    if (!stream) return;  // open() will try again, and report, when the song is actually played
    stream->preload(4000);
    std::unique_ptr<lyric::core::HttpInputStream> evicted;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        while (warm_.size() >= kMaxWarm) {  // keep only the newest few
            auto oldest = warm_.begin();
            for (auto it = warm_.begin(); it != warm_.end(); ++it) {
                if (it->second.when < oldest->second.when) oldest = it;
            }
            evicted = std::move(oldest->second.stream);
            warm_.erase(oldest);
        }
        warm_[videoId] = WarmEntry{std::move(stream), std::chrono::steady_clock::now()};
    }
    log(QStringLiteral("%1: ready to play (prepared in %2 s)").arg(videoId).arg(timer.elapsed() / 1000.0, 0, 'f', 1));
}

std::unique_ptr<lyric::core::IInputStream> YtResolver::open(const std::string& uri) {
    const QString id = idFromUri(QString::fromStdString(uri));
    QElapsedTimer timer;
    timer.start();
    if (auto warmStream = takeWarm(id)) {
        log(QStringLiteral("%1: connected in %2 s (prepared in advance)").arg(id).arg(timer.elapsed() / 1000.0, 0, 'f', 1));
        return warmStream;
    }
    // Two tries: a saved address can have gone stale (another network, a restart of YouTube's servers), then ask again.
    for (int attempt = 0; attempt < 2; ++attempt) {
        QString error;
        const auto resolved = resolve(id, &error);
        if (!resolved) {
            std::cerr << "yt: " << error.toStdString() << "\n";
            return nullptr;
        }
        timer.restart();
        QString openError;
        auto stream = openStream(*resolved, id, &openError);
        if (stream) {
            log(QStringLiteral("%1: connected in %2 s (%3 %4 kbps)").arg(id).arg(timer.elapsed() / 1000.0, 0, 'f', 1).arg(resolved->codec).arg(static_cast<int>(resolved->bitrateKbps)));
            return stream;
        }
        forget(id);
        const QString message = QObject::tr("Could not open the stream (%1).").arg(openError);
        std::cerr << "yt: " << message.toStdString() << "\n";
        {
            std::lock_guard<std::mutex> lock(mutex_);
            lastError_ = message;
        }
        log(QStringLiteral("%1: %2%3").arg(id, message, attempt == 0 ? QStringLiteral(" - asking again") : QString()));
    }
    return nullptr;
}

QString YtResolver::lastError() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return lastError_;
}

void YtResolver::forget(const QString& videoId) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        cache_.erase(videoId);
        warm_.erase(videoId);
    }
    saveCache();
}

} // namespace lyric::ui
