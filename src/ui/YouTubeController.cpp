#include "YouTubeController.hpp"

#include "Lyric/core/RecentList.hpp"

#include <QSet>

#include "CoverImageProvider.hpp"
#include "LibraryController.hpp"
#include "PlayerController.hpp"
#include "PulseController.hpp"
#include "SeriesController.hpp"

#include "Lyric/core/FeedMix.hpp"
#include "Lyric/core/HttpInputStream.hpp"

#include <QCryptographicHash>
#include <QDesktopServices>
#include <QElapsedTimer>
#include <QImage>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QUrl>
#include <QUrlQuery>

#include <algorithm>
#include <cmath>

namespace lyric::ui {

namespace {

/// Adds text to a diagnostic buffer but keeps only the last 16 KB, so a noisy or never-ending program cannot use
/// up memory (the end of its output is what explains a failure).
void appendBounded(QString& buffer, const QString& more) {
    constexpr int kKeep = 16 * 1024;
    buffer += more;
    if (buffer.size() > kKeep) buffer.remove(0, buffer.size() - kKeep);
}

constexpr const char* kBrowserAgent =
    "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/124.0 Safari/537.36";
constexpr const char* kMusicHost = "https://music.youtube.com";
constexpr const char* kWebHost = "https://www.youtube.com";

QString utf8Path(const QString& p) {
    return QDir::toNativeSeparators(p);
}

QString sizeText(double bytesPerSecond) {
    if (bytesPerSecond <= 0) return {};
    if (bytesPerSecond >= 1024 * 1024) return QStringLiteral("%1 MB/s").arg(bytesPerSecond / (1024 * 1024), 0, 'f', 1);
    return QStringLiteral("%1 KB/s").arg(bytesPerSecond / 1024, 0, 'f', 0);
}

QString etaText(double seconds) {
    if (seconds <= 0) return {};
    const int s = static_cast<int>(seconds + 0.5);
    return QStringLiteral("%1:%2 left").arg(s / 60).arg(s % 60, 2, 10, QLatin1Char('0'));
}

bool isNetworkDown(QNetworkReply::NetworkError e) {
    switch (e) {
        case QNetworkReply::ConnectionRefusedError:
        case QNetworkReply::RemoteHostClosedError:
        case QNetworkReply::HostNotFoundError:
        case QNetworkReply::TimeoutError:
        case QNetworkReply::OperationCanceledError:
        case QNetworkReply::TemporaryNetworkFailureError:
        case QNetworkReply::NetworkSessionFailedError:
        case QNetworkReply::UnknownNetworkError:
        case QNetworkReply::ProxyConnectionRefusedError:
        case QNetworkReply::ProxyNotFoundError:
            return true;
        default:
            return false;
    }
}

QString regionCode() {
    const QStringList parts = QLocale::system().name().split(QLatin1Char('_'));
    return parts.size() > 1 ? parts[1] : QStringLiteral("US");
}

QString languageCode() {
    return QLocale::system().name().section(QLatin1Char('_'), 0, 0).isEmpty() ? QStringLiteral("en")
                                                                                : QLocale::system().name().section(QLatin1Char('_'), 0, 0);
}

FeedItem itemFromVariant(const QVariantMap& m) {
    FeedItem i;
    i.kind = m.value(QStringLiteral("kind")).toString();
    i.videoId = m.value(QStringLiteral("videoId")).toString();
    i.playlistId = m.value(QStringLiteral("playlistId")).toString();
    i.browseId = m.value(QStringLiteral("browseId")).toString();
    i.title = m.value(QStringLiteral("title")).toString();
    i.subtitle = m.value(QStringLiteral("subtitle")).toString();
    i.thumb = m.value(QStringLiteral("thumb")).toString();
    i.duration = m.value(QStringLiteral("duration")).toString();
    return i;
}

QString artistKeyFor(const FeedItem& item) {
    QString artist = item.subtitle;
    artist = artist.section(QChar(0x2022), 0, 0).section(QChar(0x00B7), 0, 0).trimmed().toLower();
    artist.remove(QRegularExpression(QStringLiteral("\\s+(official audio|official video|lyrics?)\\s*$"), QRegularExpression::CaseInsensitiveOption));
    return artist.simplified();
}

} // namespace

// ============================================================================ set-up

YouTubeController::YouTubeController(PlayerController* player, LibraryController* library, SeriesController* series,
                                     const QString& settingsFile, const QString& cacheDir, QObject* parent)
    : QObject(parent),
      player_(player),
      library_(library),
      series_(series),
      store_(settingsFile.toStdString()),
      cacheDir_(cacheDir),
      resolver_(std::make_shared<YtResolver>(ytdlpShared_)),
      downloads_(new RecordListModel({"id", "title", "subtitle", "thumb", "state", "progress", "detail", "path", "label", "kind"}, this)) {
    store_.load();
    QDir().mkpath(cacheDir_);
    ytdlp_.setConfiguredPaths(QString::fromStdString(store_.getString("ytdlpPath")), QString::fromStdString(store_.getString("ffmpegPath")));
    ytdlp_.setCookiesBrowser(QString::fromStdString(store_.getString("cookiesBrowser")));
    // Stream addresses are kept between runs (each is good for hours), and the yt-dlp helpers start loading now,
    // so the first song of the session does not pay for starting Python and yt-dlp.
    resolver_->setCacheFile(QDir(cacheDir_).filePath(QStringLiteral("stream_links.json")));
    helperAllowed_ = qEnvironmentVariableIntValue("LYRIC_NO_YT_HELPER") == 0;
    refreshHelpers(false);

    fallbackMusic_ = {QStringLiteral("Top hits right now|top music hits this week"),
                      QStringLiteral("New releases|new music releases this week official audio"),
                      QStringLiteral("Chill|chill songs playlist"),
                      QStringLiteral("Afrobeats|afrobeats new songs"),
                      QStringLiteral("Hip-hop and rap|new hip hop rap songs"),
                      QStringLiteral("Focus|instrumental focus music")};
    fallbackYoutube_ = {QStringLiteral("Trending now|trending videos today"), QStringLiteral("Tech and gadgets|latest tech reviews"),
                        QStringLiteral("Live performances|live concert performance full"), QStringLiteral("Documentaries|documentary full film")};

    searchTimer_.setSingleShot(true);
    searchTimer_.setInterval(110);  // short debounce: responsive without firing a request for every keystroke
    connect(&searchTimer_, &QTimer::timeout, this, [this] {
        const int serial = ++searchSerial_;
        if (searchQuery_.trimmed().isEmpty()) {
            searchResults_.clear();
            searching_ = false;
            emit searchChanged();
            return;
        }
        searching_ = true;
        emit searchChanged();
        searchMedia(searchQuery_.trimmed(), searchMode_, 24,
                [this, serial](QList<FeedItem> items) {
                    if (serial != searchSerial_) return;  // a newer search replaced this one
                    searchResults_.clear();
                    for (const FeedItem& i : items) {
                        if (!player_ || player_->allowExplicit() || !i.explicitContent) searchResults_ << i.toVariant();
                    }
                    searching_ = false;
                    if (items.isEmpty()) emit message(tr("Nothing found."));
                    emit searchChanged();
                });
    });

    publishTimer_.setSingleShot(true);
    publishTimer_.setInterval(200);
    connect(&publishTimer_, &QTimer::timeout, this, [this] {
        publishDirty_ = false;
        publishDownloads();
    });

    // When a streamed song starts, fetch its picture for the player.
    if (player_) {
        connect(player_, &PlayerController::trackStarted, this, [this](const QString& path) {
            if (path.startsWith(QLatin1String("yt://"))) {
                fetchCover(path, thumbFor_.value(path));
                prefetch(sessionIdsAfter(YtResolver::idFromUri(path), 2));  // the next songs are looked up while this one plays
            }
        });
    }

    // Timing lines from the resolver (any thread) go to the stream log.
    prefetchPool_.setMaxThreadCount(2);
    flatPool_.setMaxThreadCount(3);
    resolver_->setLogger([self = QPointer<YouTubeController>(this)](const QString& line) {
        if (!self) return;
        QMetaObject::invokeMethod(self.data(), [self, line] { if (self) self->appendLog(line); }, Qt::QueuedConnection);
    });
    // When the online list is nearly finished, more songs like the last one are added.
    if (player_) {
        connect(player_, &PlayerController::onlineQueueLow, this, &YouTubeController::extendRadio);
    }

    loadRecentSearches();
    loadCachedFeed();
    queryVersion();
}

YouTubeController::~YouTubeController() {
    ytdlp_.cancelBlockingRuns();  // look-aheads still waiting for YouTube stop now
    prefetchPool_.clear();
    for (Job& job : jobs_) {
        if (job.process) {
            job.process->disconnect(this);
            job.process->kill();
            job.process->waitForFinished(1500);
        }
    }
}

bool YouTubeController::httpsStreaming() const {
    return lyric::core::HttpInputStream::httpsAvailable();
}

QString YouTubeController::downloadsRoot() {
    QString music = QStandardPaths::writableLocation(QStandardPaths::MusicLocation);
    if (music.isEmpty()) music = QDir::home().filePath(QStringLiteral("Music"));
    return QDir(music).filePath(QStringLiteral("Lyric Downloads"));
}

QString YouTubeController::downloadFolder() const {
    const QString chosen = QString::fromStdString(store_.getString("downloadDir"));
    return chosen.isEmpty() ? downloadsRoot() : chosen;
}

void YouTubeController::setDownloadFolder(const QString& folder) {
    store_.setString("downloadDir", folder.trimmed().toStdString());
    store_.save();
    foldersEnsured_ = false;
    emit toolsChanged();
}

void YouTubeController::setExtractorPath(const QString& path) {
    store_.setString("ytdlpPath", path.trimmed().toStdString());
    store_.save();
    ytdlp_.setConfiguredPaths(QString::fromStdString(store_.getString("ytdlpPath")), QString::fromStdString(store_.getString("ffmpegPath")));
    refreshHelpers(true);
    queryVersion();
    emit toolsChanged();
}

void YouTubeController::setFfmpegPath(const QString& path) {
    store_.setString("ffmpegPath", path.trimmed().toStdString());
    store_.save();
    ytdlp_.setConfiguredPaths(QString::fromStdString(store_.getString("ytdlpPath")), QString::fromStdString(store_.getString("ffmpegPath")));
    emit toolsChanged();
}

void YouTubeController::setCookiesBrowser(const QString& browser) {
    store_.setString("cookiesBrowser", browser.trimmed().toStdString());
    store_.save();
    ytdlp_.setCookiesBrowser(browser);
    refreshHelpers(true);  // the helpers take the browser login when they start
    emit toolsChanged();
}

// ============================================================================ the feed

QNetworkReply* YouTubeController::post(const QString& host, const QByteArray& body, const QString& path, const QString& clientName,
                                       const QString& clientVersion) {
    const QString base = endpointOverride_.isEmpty() ? host : endpointOverride_;
    QNetworkRequest request{QUrl(base + path)};
    request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    request.setHeader(QNetworkRequest::UserAgentHeader, QString::fromLatin1(kBrowserAgent));
    request.setRawHeader("Origin", host.toUtf8());
    request.setRawHeader("Referer", (host + QLatin1Char('/')).toUtf8());
    request.setRawHeader("X-Goog-Api-Format-Version", "1");
    request.setRawHeader("X-YouTube-Client-Name", clientName == QLatin1String(YtFeed::kMusicClientName) ? "67" : "1");
    request.setRawHeader("X-YouTube-Client-Version", clientVersion.toUtf8());
    request.setTransferTimeout(9000);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    return network_.post(request, body);
}

void YouTubeController::setStatus(const QString& text, bool online) {
    if (text == status_ && online == online_) return;
    status_ = text;
    online_ = online;
    emit statusChanged();
}

void YouTubeController::refresh() {
    if (pending_ > 0) return;
    musicOk_ = youtubeOk_ = false;
    musicContinuation_.clear();
    pending_ = 2;
    emit loadingChanged();
    startFeedRequest(true);
    startFeedRequest(false);
    buildDiscover();  // a new plan every time: other genres, other artists, other words
}

void YouTubeController::startFeedRequest(bool music) {
    const QByteArray body = music ? YtFeed::musicHomeRequest(languageCode(), regionCode()) : YtFeed::youtubeHomeRequest(languageCode(), regionCode());
    QNetworkReply* reply = post(QString::fromLatin1(music ? kMusicHost : kWebHost), body, QStringLiteral("/youtubei/v1/browse?prettyPrint=false"),
                                QString::fromLatin1(music ? YtFeed::kMusicClientName : YtFeed::kWebClientName),
                                QString::fromLatin1(music ? YtFeed::kMusicClientVersion : YtFeed::kWebClientVersion));
    connect(reply, &QNetworkReply::finished, this, [this, reply, music] {
        reply->deleteLater();
        const QByteArray raw = reply->readAll();
        (music ? lastMusicRaw_ : lastYoutubeRaw_) = raw;
        const bool down = reply->error() != QNetworkReply::NoError && isNetworkDown(reply->error());
        FeedPage page;
        if (reply->error() == QNetworkReply::NoError) {
            const QJsonDocument doc = QJsonDocument::fromJson(raw);
            if (doc.isObject()) {
                page = music ? YtFeed::parseMusicHome(doc.object()) : YtFeed::parseYoutubeHome(doc.object());
            }
        }
        if (!page.sections.isEmpty()) {
            finishFeedRequest(music, page, true);
        } else if (down) {
            online_ = false;
            finishFeedRequest(music, FeedPage(), false);
        } else {
            runFallback(music);  // YouTube answered, but not in a shape we can read: search instead
        }
    });
}

void YouTubeController::finishFeedRequest(bool music, const FeedPage& page, bool ok) {
    if (music) {
        musicSections_ = page.sections;
        musicContinuation_ = page.continuation;
        musicOk_ = ok;
    } else {
        youtubeSections_ = page.sections;
        youtubeOk_ = ok;
    }
    if (--pending_ <= 0) {
        pending_ = 0;
        finishAll();
    }
}

void YouTubeController::runFallback(bool music) {
    const QStringList queries = music ? fallbackMusic_ : fallbackYoutube_;
    struct Shared {
        QVector<FeedSection> sections;
        int remaining = 0;
        QString error;
    };
    auto shared = std::make_shared<Shared>();
    shared->sections.resize(queries.size());
    shared->remaining = queries.size();
    if (queries.isEmpty()) {
        finishFeedRequest(music, FeedPage(), false);
        return;
    }
    for (int i = 0; i < queries.size(); ++i) {
        const QString title = queries[i].section(QLatin1Char('|'), 0, 0);
        const QString query = queries[i].section(QLatin1Char('|'), 1);
        runFlat(QStringLiteral("ytsearch12:") + query, 12, music ? QStringLiteral("song") : QStringLiteral("video"),
                [this, shared, i, title, music](QList<FeedItem> items, QString error) {
                    shared->sections[i].title = title;
                    shared->sections[i].source = music ? QStringLiteral("music") : QStringLiteral("youtube");
                    shared->sections[i].items = items;
                    if (!error.isEmpty()) shared->error = error;
                    if (--shared->remaining > 0) return;
                    FeedPage page;
                    for (const FeedSection& s : std::as_const(shared->sections)) {
                        if (!s.items.isEmpty()) page.sections.append(s);
                    }
                    if (page.sections.isEmpty() && !shared->error.isEmpty()) emit message(shared->error);
                    finishFeedRequest(music, page, !page.sections.isEmpty());
                });
    }
}

QVariantList YouTubeController::sectionsToVariant(const QList<FeedSection>& sections) const {
    QVariantList list;
    for (const FeedSection& s : sections) list << s.toVariant();
    return list;
}

void YouTubeController::rebuildFeed() {
    // Music is the listener-focused destination: taste-planned mixes and music-only home shelves.
    musicShelves_ = discoverShelves_;
    const QVariantList homeMusic = sectionsToVariant(musicSections_);
    for (const QVariant& shelf : homeMusic) musicShelves_ << shelf;
    youtubeShelves_ = sectionsToVariant(youtubeSections_);
    if (pulse_) {
        // One recording appears once: another upload of a song already on a shelf (an "Official Audio" next to the
        // "Topic" one, a lyric video of the same song) is dropped; versions (live, remix, sped up) stay.
        musicShelves_ = pulse_->dedupeShelves(musicShelves_);
        youtubeShelves_ = pulse_->dedupeShelves(youtubeShelves_);
    }

    // For You is deliberately broader: weave roughly 60% music and 40% general YouTube.
    // Interleave so non-music discovery is visible without scrolling past every music shelf.
    forYou_.clear();
    const int youtubeCount = youtubeShelves_.size();
    // When both sources exist, choose enough music shelves to keep the visible feed near 60/40.
    // The complete music catalogue remains available in the Music tab.
    const int musicCount = static_cast<int>(musicShelves_.size());
    const int musicLimit = youtubeCount > 0 ? std::min(musicCount, (youtubeCount * 3 + 1) / 2) : musicCount;
    int mi = 0, yi = 0;
    while (mi < musicLimit || yi < youtubeCount) {
        for (int n = 0; n < 3 && mi < musicLimit; ++n) forYou_ << musicShelves_[mi++];
        for (int n = 0; n < 2 && yi < youtubeCount; ++n) forYou_ << youtubeShelves_[yi++];
    }
    emit feedChanged();
}

void YouTubeController::finishAll() {
    const bool gotSomething = !musicSections_.isEmpty() || !youtubeSections_.isEmpty() || !discoverShelves_.isEmpty();
    if (gotSomething) {
        fromCache_ = false;
        rebuildFeed();
        saveCachedFeed();
        setStatus(QString(), true);
        prewarmFeed();
    } else if (!forYou_.isEmpty()) {
        fromCache_ = true;  // keep showing the saved feed
        setStatus(online_ ? tr("The music service did not give a feed. Showing the last one saved.") : tr("You are offline. Showing the last feed saved."), online_);
    } else {
        setStatus(online_ ? tr("Could not load online music. Check yt-dlp in Settings.") : tr("You are offline."), online_);
    }
    emit loadingChanged();
    emit feedChanged();
}

void YouTubeController::loadMore() {
    if (musicContinuation_.isEmpty() || loadingMore_ || pending_ > 0) return;
    loadingMore_ = true;
    emit feedChanged();
    const QString token = QString::fromUtf8(QUrl::toPercentEncoding(musicContinuation_));
    QNetworkReply* reply = post(QString::fromLatin1(kMusicHost),
                                YtFeed::continuationRequest(QString::fromLatin1(YtFeed::kMusicClientName), QString::fromLatin1(YtFeed::kMusicClientVersion),
                                                            languageCode(), regionCode()),
                                QStringLiteral("/youtubei/v1/browse?ctoken=%1&continuation=%1&type=next&prettyPrint=false").arg(token),
                                QString::fromLatin1(YtFeed::kMusicClientName), QString::fromLatin1(YtFeed::kMusicClientVersion));
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        reply->deleteLater();
        loadingMore_ = false;
        const QJsonDocument doc = QJsonDocument::fromJson(reply->readAll());
        FeedPage page;
        if (reply->error() == QNetworkReply::NoError && doc.isObject()) page = YtFeed::parseMusicContinuation(doc.object());
        musicContinuation_ = page.continuation;
        // Do not repeat a shelf already shown.
        for (const FeedSection& s : page.sections) {
            const bool known = std::any_of(musicSections_.begin(), musicSections_.end(), [&](const FeedSection& k) { return k.title == s.title; });
            if (!known) musicSections_.append(s);
        }
        rebuildFeed();
    });
}

void YouTubeController::saveFeedDiagnostics() {
    const QString dir = QDir(cacheDir_).filePath(QStringLiteral("diagnostics"));
    QDir().mkpath(dir);
    auto write = [&](const char* name, const QByteArray& data) {
        QFile f(QDir(dir).filePath(QString::fromLatin1(name)));
        if (f.open(QIODevice::WriteOnly)) f.write(data);
    };
    write("feed-music.json", lastMusicRaw_);
    write("feed-youtube.json", lastYoutubeRaw_);
    emit message(tr("Saved the raw feed answers in %1").arg(utf8Path(dir)));
    QDesktopServices::openUrl(QUrl::fromLocalFile(dir));
}

void YouTubeController::loadCachedFeed() {
    QFile f(QDir(cacheDir_).filePath(QStringLiteral("feed.json")));
    if (!f.open(QIODevice::ReadOnly)) return;
    const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
    auto read = [](const QJsonArray& a) {
        QList<FeedSection> out;
        for (const QJsonValue& v : a) {
            const QJsonObject s = v.toObject();
            FeedSection section;
            section.title = s.value(QLatin1String("title")).toString();
            section.source = s.value(QLatin1String("source")).toString();
            for (const QJsonValue& iv : s.value(QLatin1String("items")).toArray()) {
                section.items.append(itemFromVariant(iv.toObject().toVariantMap()));
            }
            if (!section.items.isEmpty()) out.append(section);
        }
        return out;
    };
    musicSections_ = read(o.value(QLatin1String("music")).toArray());
    youtubeSections_ = read(o.value(QLatin1String("youtube")).toArray());
    if (!musicSections_.isEmpty() || !youtubeSections_.isEmpty()) {
        fromCache_ = true;
        rebuildFeed();
    }
}

void YouTubeController::saveCachedFeed() {
    auto write = [](const QList<FeedSection>& sections) {
        QJsonArray a;
        for (const FeedSection& s : sections) a.append(QJsonObject::fromVariantMap(s.toVariant()));
        return a;
    };
    QFile f(QDir(cacheDir_).filePath(QStringLiteral("feed.json")));
    if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        f.write(QJsonDocument(QJsonObject{{"music", write(musicSections_)}, {"youtube", write(youtubeSections_)}}).toJson(QJsonDocument::Compact));
    }
}

// ============================================================================ yt-dlp listings

void YouTubeController::runFlat(const QString& target, int count, const QString& kind,
                                std::function<void(QList<FeedItem>, QString)> done) {
    flatQueue_.append(FlatTask{target, count, kind, std::move(done)});
    pumpFlatQueue();
}

void YouTubeController::pumpFlatQueue() {
    while (flatRunning_ < 3 && !flatQueue_.isEmpty()) {
        FlatTask task = flatQueue_.takeFirst();
        if (!ytdlp_.available()) {
            task.done({}, tr("yt-dlp was not found. Install it from Settings."));
            continue;
        }
        // First choice: the helpers that keep yt-dlp loaded (no start-up cost per search or list).
        YtWorkerPool* pool = resolver_->workers();
        if (!task.noHelper && pool && helperAllowed_ && pool->state() != YtWorkerPool::State::Unavailable) {
            ++flatRunning_;
            QPointer<YouTubeController> self(this);
            flatPool_.start([self, pool, task] {
                QString err;
                bool failed = false;
                const auto info = pool->flat(task.target, task.count, 45000, &err, &failed);
                if (!self) return;
                QMetaObject::invokeMethod(self.data(), [self, task, info, err, failed] {
                    if (!self) return;
                    --self->flatRunning_;
                    if (!info && failed) {  // the helper could not be used: yt-dlp itself, as before
                        FlatTask retry = task;
                        retry.noHelper = true;
                        self->flatQueue_.prepend(retry);
                        self->pumpFlatQueue();
                        return;
                    }
                    QList<FeedItem> items;
                    QString error;
                    if (!info) {
                        error = YtDlp::friendlyError(err, tr("The online service did not answer."));
                    } else {
                        items = YtFeed::parseFlatList(*info, task.kind);
                        if (items.isEmpty()) error = tr("Nothing found.");
                    }
                    task.done(items, error);
                    self->pumpFlatQueue();
                }, Qt::QueuedConnection);
            });
            continue;
        }
        ++flatRunning_;
        QProcess* process = ytdlp_.makeProcess({QStringLiteral("--flat-playlist"), QStringLiteral("--yes-playlist"), QStringLiteral("--playlist-end"),
                                                QString::number(task.count), QStringLiteral("-J"), task.target},
                                               this);
        auto timeout = new QTimer(process);
        timeout->setSingleShot(true);
        connect(timeout, &QTimer::timeout, process, [process] { process->kill(); });
        timeout->start(60000);
        connect(process, &QProcess::finished, this, [this, process, task](int exitCode, QProcess::ExitStatus status) {
            --flatRunning_;
            const QByteArray out = process->readAllStandardOutput();
            const QString err = QString::fromUtf8(process->readAllStandardError());
            process->deleteLater();
            QList<FeedItem> items;
            QString error;
            if (status != QProcess::NormalExit || exitCode != 0) {
                error = YtDlp::friendlyError(err, tr("The online service did not answer."));
            } else {
                const QJsonDocument doc = QJsonDocument::fromJson(out);
                items = YtFeed::parseFlatList(doc.object(), task.kind);
                if (items.isEmpty()) error = tr("Nothing found.");
            }
            task.done(items, error);
            pumpFlatQueue();
        });
        connect(process, &QProcess::errorOccurred, this, [this, process, task](QProcess::ProcessError e) {
            if (e != QProcess::FailedToStart) return;
            --flatRunning_;
            process->deleteLater();
            task.done({}, tr("yt-dlp could not be started."));
            pumpFlatQueue();
        });
        process->start();
    }
}

void YouTubeController::search(const QString& query) {
    if (query == searchQuery_) return;
    searchQuery_ = query;
    ++searchSerial_;
    if (query.trimmed().isEmpty()) {
        searchTimer_.stop();
        searchResults_.clear();
        searching_ = false;
        emit searchChanged();
        return;
    }
    // A recent result is shown immediately instead of waiting for the debounce timer.
    // The normal request path still refreshes expired entries in the background on the next query.
    const QString cacheKey = searchKey(query);
    const auto cached = searchCache_.constFind(cacheKey);
    if (cached != searchCache_.constEnd() && QDateTime::currentSecsSinceEpoch() - cached->first < 15 * 60) {
        searchTimer_.stop();
        searchResults_.clear();
        for (const FeedItem& item : cached->second) {
            if (!player_ || player_->allowExplicit() || !item.explicitContent) searchResults_ << item.toVariant();
        }
        searching_ = false;
        emit searchChanged();
        return;
    }
    searching_ = true;
    emit searchChanged();
    searchTimer_.start();
}

namespace {
QString recentKeyOf(const QVariantMap& item) {
    for (const char* field : {"videoId", "browseId", "playlistId"}) {
        const QString v = item.value(QLatin1String(field)).toString();
        if (!v.isEmpty()) return v;
    }
    return item.value(QStringLiteral("title")).toString();
}
}  // namespace

void YouTubeController::loadRecentSearches() {
    recentSearches_.clear();
    const QJsonDocument doc = QJsonDocument::fromJson(QByteArray::fromStdString(store_.getString("recentSearches")));
    for (const QJsonValue& v : doc.array()) {
        const QVariantMap item = v.toObject().toVariantMap();
        if (!item.value(QStringLiteral("title")).toString().isEmpty() &&
            static_cast<std::size_t>(recentSearches_.size()) < core::kMaxRecentSearches) {
            recentSearches_ << item;  // (a list saved by an older version may be longer: keep the newest 15)
        }
    }
}

void YouTubeController::saveRecentSearches() {
    QJsonArray array;
    for (const QVariant& v : recentSearches_) array.append(QJsonObject::fromVariantMap(v.toMap()));
    store_.setString("recentSearches", QJsonDocument(array).toJson(QJsonDocument::Compact).toStdString());
    store_.save();
}

void YouTubeController::rememberSearch(const QVariantMap& item) {
    const QString key = recentKeyOf(item);
    if (key.isEmpty()) return;
    QVariantMap kept;  // only what the list shows and what is needed to play it again
    for (const char* field : {"kind", "videoId", "playlistId", "browseId", "title", "subtitle", "thumb", "duration", "explicit", "playable", "meta", "avatar"}) {
        if (item.contains(QLatin1String(field))) kept.insert(QLatin1String(field), item.value(QLatin1String(field)));
    }
    // Newest first; at most 15 (the oldest one is dropped first); searching the same thing again just moves it up.
    core::pushRecentFifo(recentSearches_, QVariant(kept),
                         [](const QVariant& a, const QVariant& b) { return recentKeyOf(a.toMap()) == recentKeyOf(b.toMap()); });
    saveRecentSearches();
    emit recentSearchesChanged();
}

QVariantList YouTubeController::videoCandidates() const {
    QVariantList out;
    QSet<QString> seen;
    const QVariantList* sources[2] = {&youtubeShelves_, &forYou_};
    for (int s = 0; s < 2; ++s) {
        for (const QVariant& shelfValue : *sources[s]) {
            const QVariantList items = shelfValue.toMap().value(QStringLiteral("items")).toList();
            for (const QVariant& itemValue : items) {
                const QVariantMap item = itemValue.toMap();
                const QString id = item.value(QStringLiteral("videoId")).toString();
                if (id.isEmpty() || !item.value(QStringLiteral("playable")).toBool() || seen.contains(id)) continue;
                if (s == 1 && item.value(QStringLiteral("kind")).toString() != QLatin1String("video")) continue;
                seen.insert(id);
                out << item;
            }
        }
    }
    return out;
}

void YouTubeController::forgetSearch(const QString& key) {
    for (int i = recentSearches_.size() - 1; i >= 0; --i) {
        if (recentKeyOf(recentSearches_[i].toMap()) == key) recentSearches_.removeAt(i);
    }
    saveRecentSearches();
    emit recentSearchesChanged();
}

void YouTubeController::clearRecentSearches() {
    recentSearches_.clear();
    saveRecentSearches();
    emit recentSearchesChanged();
}

QString YouTubeController::searchKey(const QString& query) const {
    return searchMode_ + QLatin1Char('|') + query.trimmed().toLower();
}

void YouTubeController::setSearchMode(const QString& mode) {
    const QString wanted = mode == QLatin1String("video") ? QStringLiteral("video") : QStringLiteral("music");
    if (wanted == searchMode_) return;
    searchMode_ = wanted;
    ++searchSerial_;  // an answer still on its way belongs to the other mode
    if (searchQuery_.trimmed().isEmpty()) {
        emit searchChanged();
        return;
    }
    // The box holds a search: show the answer for the new mode (at once when it was asked before).
    searchResults_.clear();
    const auto cached = searchCache_.constFind(searchKey(searchQuery_));
    if (cached != searchCache_.constEnd() && QDateTime::currentSecsSinceEpoch() - cached->first < 15 * 60) {
        searchTimer_.stop();
        for (const FeedItem& item : cached->second) {
            if (!player_ || player_->allowExplicit() || !item.explicitContent) searchResults_ << item.toVariant();
        }
        searching_ = false;
    } else {
        searching_ = true;
        searchTimer_.start();
    }
    emit searchChanged();
}

// ============================================================================ playing

double YouTubeController::parseDuration(const QString& text) {
    const QStringList parts = text.split(QLatin1Char(':'));
    if (parts.isEmpty() || text.isEmpty()) return 0;
    double seconds = 0;
    for (const QString& p : parts) seconds = seconds * 60 + p.toDouble();
    return seconds;
}

QVariantMap YouTubeController::describe(const QVariantMap& item) {
    QVariantMap out = item;
    const QString id = item.value(QStringLiteral("videoId")).toString();
    const QString address = YtResolver::uriFor(id);
    player_->describeExternalTrack(address, item.value(QStringLiteral("title")).toString(), item.value(QStringLiteral("subtitle")).toString(),
                                   collectionOpen_ ? collectionTitle_ : QString(), parseDuration(item.value(QStringLiteral("duration")).toString()));
    thumbFor_[address] = item.value(QStringLiteral("thumb")).toString();
    if (!id.isEmpty()) {
        if (seedItems_.size() > 300) seedItems_.clear();
        seedItems_.insert(id, itemFromVariant(item));
    }
    player_->markExplicit(address, item.value(QStringLiteral("explicit")).toBool());
    fetchSkipSegments(id, parseDuration(item.value(QStringLiteral("duration")).toString()));
    if (!item.value(QStringLiteral("genre")).toString().isEmpty()) {
        player_->setGenreHint(address, item.value(QStringLiteral("genre")).toString());
    }
    out[QStringLiteral("address")] = address;
    return out;
}

QString YouTubeController::coverFilePath(const QString& thumbUrl) const {
    return CoverImageProvider::cachedThumbPath(thumbUrl);  // the cards and the player share one copy
}

void YouTubeController::fetchCover(const QString& address, const QString& thumbUrl) {
    if (thumbUrl.isEmpty()) return;
    const QString file = coverFilePath(thumbUrl);
    if (QFileInfo::exists(file)) {
        player_->setExternalCover(address, file);
        return;
    }
    QDir().mkpath(QFileInfo(file).absolutePath());
    QNetworkRequest request{QUrl(thumbUrl)};
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    request.setTransferTimeout(10000);
    QNetworkReply* reply = network_.get(request);
    connect(reply, &QNetworkReply::finished, this, [this, reply, address, file] {
        reply->deleteLater();
        if (reply->error() != QNetworkReply::NoError) return;
        const QByteArray data = reply->readAll();
        if (data.isEmpty()) return;
        QFile out(file);
        if (out.open(QIODevice::WriteOnly)) {
            out.write(data);
            out.close();
            player_->setExternalCover(address, file);
        }
    });
}

void YouTubeController::watchForFailure(const QString& address) {
    QTimer::singleShot(25000, this, [this, address] {
        if (player_->currentPath() != address && !resolver_->lastError().isEmpty()) {
            emit message(resolver_->lastError());
        }
    });
}

void YouTubeController::play(const QVariantMap& item) {
    playList({item}, 0);
}

void YouTubeController::playList(const QVariantList& items, int startAt) {
    if (!ytdlp_.available()) {
        emit message(tr("yt-dlp was not found. Install it from Settings."));
        return;
    }
    QStringList addresses;
    sessionQuery_.clear();
    QSet<QString> listed;  // the same song twice in one list would show (and play) twice
    int firstIndex = 0;
    int skippedExplicit = 0;
    for (int i = 0; i < items.size(); ++i) {
        const QVariantMap item = items[i].toMap();
        if (item.value(QStringLiteral("videoId")).toString().isEmpty()) continue;
        if (listed.contains(item.value(QStringLiteral("videoId")).toString())) {
            continue;  // a repeat is not in the list, so it does not move the chosen song's place either
        }
        listed.insert(item.value(QStringLiteral("videoId")).toString());
        if (!player_->allowExplicit() && item.value(QStringLiteral("explicit")).toBool()) {
            ++skippedExplicit;  // explicit songs are turned off in Settings
            continue;
        }
        if (i < startAt) ++firstIndex;
        const QVariantMap described = describe(item);
        addresses << described.value(QStringLiteral("address")).toString();
        sessionQuery_[item.value(QStringLiteral("videoId")).toString()] = item.value(QStringLiteral("subtitle")).toString() + QLatin1Char(' ') + item.value(QStringLiteral("title")).toString();
    }
    if (addresses.isEmpty()) {
        emit message(skippedExplicit > 0 ? tr("Explicit songs are turned off (Settings, Content & Visuals).") : tr("Nothing here can be played."));
        return;
    }
    if (skippedExplicit > 0) {
        emit message(tr("Skipped %n explicit song(s).", "", skippedExplicit));
    }
    const QStringList ordered = addresses.mid(std::min<int>(firstIndex, static_cast<int>(addresses.size()) - 1));
    // A new online list: it is its own thing (never mixed with the library) and starts afresh.
    sessionIds_.clear();
    sessionSeen_.clear();
    radioBusy_ = false;
    radioFallbackAttempted_.clear();
    sessionArtistCounts_.clear();
    sessionArtist_.clear();
    if (pulse_) {
        // The list is the start of a radio about the chosen song; what is in it is never offered again.
        QList<FeedItem> listed;
        FeedItem seed;
        const int seedIndex = std::clamp(startAt, 0, static_cast<int>(items.size()) - 1);
        for (int i = 0; i < items.size(); ++i) {
            const FeedItem f = itemFromVariant(items[i].toMap());
            if (f.videoId.isEmpty()) continue;
            listed << f;
            if (i == seedIndex || seed.videoId.isEmpty()) seed = f;
        }
        if (!seed.videoId.isEmpty()) pulse_->beginRadio(seed, listed);
    }
    for (const QString& a : ordered) {
        const QString id = YtResolver::idFromUri(a);
        sessionIds_ << id;
        sessionSeen_.insert(id);
    }
    for (const QVariant& value : items) {
        const FeedItem item = itemFromVariant(value.toMap());
        const QString videoId = item.videoId;
        if (videoId.isEmpty() || !sessionSeen_.contains(videoId) || sessionArtist_.contains(videoId)) continue;
        const QString artist = artistKeyFor(item);
        if (!artist.isEmpty()) {
            ++sessionArtistCounts_[artist];
            sessionArtist_[videoId] = artist;
        }
    }
    emit message(resolver_->isReady(YtResolver::idFromUri(ordered.first())) ? tr("Starting...") : tr("Finding the stream..."));
    player_->playOnline(ordered);
    prefetch(sessionIds_.mid(1, 2));  // while the first plays, the next two are looked up
    watchForFailure(ordered.first());
}

QStringList YouTubeController::sessionIdsAfter(const QString& videoId, int count) const {
    const int at = sessionIds_.indexOf(videoId);
    if (at < 0) return {};
    return sessionIds_.mid(at + 1, count);
}

void YouTubeController::prefetch(const QStringList& videoIds) {
    for (const QString& id : videoIds) {
        if (id.isEmpty() || resolver_->isWarm(id)) continue;
        // Look it up, connect, and load the first piece, so it starts the moment it is wanted.
        prefetchPool_.start([resolver = resolver_, id] { resolver->warm(id); });
    }
}

void YouTubeController::refreshHelpers(bool restart) {
    // The helpers need a yt-dlp that is installed; after an install, an update or a change of paths they start again.
    const bool wanted = helperAllowed_ && ytdlp_.available();
    resolver_->setWorkersEnabled(wanted);
    if (!wanted) return;
    if (restart) resolver_->restartWorkers(); else resolver_->startWorkers();
    if (!helperWatched_) {
        if (auto* pool = resolver_->workers()) {
            helperWatched_ = true;
            connect(pool, &YtWorkerPool::stateChanged, this, &YouTubeController::toolsChanged);
        }
    }
}

QString YouTubeController::helperStatus() const {
    const auto* pool = resolver_->workers();
    if (!pool) return tr("Not started. Songs are looked up by running yt-dlp each time, which takes several seconds.");
    switch (pool->state()) {
        case YtWorkerPool::State::Ready: return tr("yt-dlp stays loaded between songs, so a look-up takes about a second. %1").arg(pool->detail());
        case YtWorkerPool::State::Unavailable: return tr("Not in use: %1 Songs are looked up the slow way.").arg(pool->detail());
        default: return tr("Starting...");
    }
}

bool YouTubeController::helperReady() const {
    const auto* pool = resolver_->workers();
    return pool && pool->state() == YtWorkerPool::State::Ready;
}

void YouTubeController::hint(const QString& videoId) {
    // The pointer rests on a card: a click is likely, so get that song ready now.
    if (videoId.isEmpty() || !ytdlp_.available() || !online_) return;
    if (hinted_.contains(videoId)) return;
    hinted_.insert(videoId);
    if (hinted_.size() > 200) hinted_.clear();
    fetchSkipSegments(videoId, 0.0);
    prefetch({videoId});
}

void YouTubeController::prewarmFeed() {
    // The first songs of the feed are the likeliest first click: look them up while the page is still being looked at.
    QStringList ids;
    for (const QVariant& shelf : musicShelves_) {
        for (const QVariant& item : shelf.toMap().value(QStringLiteral("items")).toList()) {
            const QString id = item.toMap().value(QStringLiteral("videoId")).toString();
            if (!id.isEmpty()) ids << id;
            if (ids.size() >= 2) break;
        }
        if (ids.size() >= 2) break;
    }
    prefetch(ids);
}

void YouTubeController::appendLog(const QString& line) {
    streamLog_ << line;
    while (streamLog_.size() > 24) streamLog_.removeFirst();
    emit streamLogChanged();
}

void YouTubeController::setOnlineAutoplay(bool on) {
    store_.setBool("onlineAutoplay", on);
    store_.save();
    emit toolsChanged();
}

// ---------------------------------------------------------------- video streams

namespace {
// "https://www.youtube.com/watch?v=ID", "https://youtu.be/ID", ".../shorts/ID" -> ID (empty if it is none of these).
QString youtubeIdOf(const QString& address) {
    const QUrl url(address);
    const QString host = url.host().toLower();
    QString id;
    if (host == QLatin1String("youtu.be")) {
        id = url.path().mid(1);
    } else if (host.endsWith(QLatin1String("youtube.com"))) {
        if (url.path() == QLatin1String("/watch")) id = QUrlQuery(url).queryItemValue(QStringLiteral("v"));
        else if (url.path().startsWith(QLatin1String("/shorts/"))) id = url.path().mid(8);
    }
    static const QRegularExpression valid(QStringLiteral("^[A-Za-z0-9_-]{11}$"));
    return valid.match(id).hasMatch() ? id : QString();
}
constexpr qint64 kStreamLifetimeSeconds = 80 * 60;  // YouTube's links last hours; this stays well inside
}  // namespace

void YouTubeController::warmVideo(const QString& videoId) {
    if (videoId.isEmpty() || !online_) return;
    const auto it = streams_.constFind(videoId);
    if (it != streams_.constEnd() && it->expiresAt > QDateTime::currentSecsSinceEpoch()) return;
    requestStreams(videoId);
}

void YouTubeController::resolveVideoStreams(const QString& url, StreamsDone done) {
    const QString id = youtubeIdOf(url);
    if (id.isEmpty()) {
        done(false, QString(), QString(), QString());
        return;
    }
    const auto it = streams_.constFind(id);
    if (it != streams_.constEnd() && it->expiresAt > QDateTime::currentSecsSinceEpoch()) {
        done(true, it->video, it->audio, it->userAgent);
        return;
    }
    streamWaiters_.insert(id, std::move(done));
    requestStreams(id);
}

void YouTubeController::requestStreams(const QString& videoId) {
    if (streamsPending_.contains(videoId)) return;
    YtWorkerPool* pool = resolver_->workers();
    if (!pool || !helperAllowed_ || pool->state() == YtWorkerPool::State::Unavailable) {
        finishStreams(videoId, std::nullopt);  // no helper: the video player looks the address up itself
        return;
    }
    streamsPending_.insert(videoId);
    QPointer<YouTubeController> self(this);
    flatPool_.start([self, pool, videoId] {
        QString err;
        bool failed = false;
        const auto info = pool->resolveStreams(videoId, 30000, &err, &failed);
        if (!self) return;
        QMetaObject::invokeMethod(self.data(), [self, videoId, info] {
            if (!self) return;
            self->streamsPending_.remove(videoId);
            self->finishStreams(videoId, info);
        }, Qt::QueuedConnection);
    });
}

void YouTubeController::finishStreams(const QString& videoId, const std::optional<QJsonObject>& info) {
    StreamSet set;
    bool ok = false;
    if (info) {
        const QJsonArray formats = info->value(QStringLiteral("requested_formats")).toArray();
        QJsonObject picture, sound;
        for (const QJsonValue& v : formats) {
            const QJsonObject f = v.toObject();
            if (f.value(QStringLiteral("url")).toString().isEmpty()) continue;
            const QString vcodec = f.value(QStringLiteral("vcodec")).toString();
            if (vcodec.isEmpty() || vcodec == QLatin1String("none")) { if (sound.isEmpty()) sound = f; }
            else if (picture.isEmpty()) picture = f;
        }
        if (picture.isEmpty() && formats.isEmpty() && !info->value(QStringLiteral("url")).toString().isEmpty()) picture = *info;  // one stream carries both
        if (!picture.isEmpty() && (formats.isEmpty() || !sound.isEmpty())) {
            set.video = picture.value(QStringLiteral("url")).toString();
            set.audio = sound.value(QStringLiteral("url")).toString();
            set.userAgent = picture.value(QStringLiteral("http_headers")).toObject().value(QStringLiteral("User-Agent")).toString();
            set.expiresAt = QDateTime::currentSecsSinceEpoch() + kStreamLifetimeSeconds;
            ok = !set.video.isEmpty();
        }
    }
    if (ok) {
        if (streams_.size() > 40) streams_.clear();
        streams_.insert(videoId, set);
    }
    const QList<StreamsDone> waiting = streamWaiters_.values(videoId);
    streamWaiters_.remove(videoId);
    for (const StreamsDone& done : waiting) {
        done(ok, set.video, set.audio, set.userAgent);
    }
}

void YouTubeController::setSkipNonMusic(bool on) {
    if (on == skipNonMusic()) return;
    store_.setBool("skipNonMusic", on);
    store_.save();
    if (!on && player_) player_->skipRegistry()->clear();  // what was found is no longer applied
    skipRequested_.clear();                                // switched on again: look songs up afresh
    emit toolsChanged();
}

// Non-music stretches come from SponsorBlock's public, community-made database. Only the first four hex
// characters of the video id's SHA-256 are sent (the service's privacy-preserving lookup); the answer lists
// every video with that prefix and the one wanted is picked out here.
void YouTubeController::fetchSkipSegments(const QString& videoId, double knownSeconds) {
    if (!player_ || videoId.isEmpty() || !skipNonMusic() || !online_) return;
    if (skipRequested_.contains(videoId)) return;
    skipRequested_.insert(videoId);
    if (skipRequested_.size() > 2000) { skipRequested_.clear(); skipRequested_.insert(videoId); }

    const QString prefix = QString::fromLatin1(QCryptographicHash::hash(videoId.toUtf8(), QCryptographicHash::Sha256).toHex().left(4));
    QUrl url(QStringLiteral("https://sponsor.ajay.app/api/skipSegments/") + prefix);
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("categories"), QStringLiteral("[\"music_offtopic\",\"sponsor\",\"selfpromo\"]"));
    query.addQueryItem(QStringLiteral("actionTypes"), QStringLiteral("[\"skip\"]"));
    query.addQueryItem(QStringLiteral("service"), QStringLiteral("YouTube"));
    url.setQuery(query);

    QNetworkRequest request(url);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    request.setTransferTimeout(8000);
    request.setRawHeader("User-Agent", "Lyric (music player)");
    QNetworkReply* reply = network_.get(request);
    connect(reply, &QNetworkReply::finished, this, [this, reply, videoId, knownSeconds] {
        reply->deleteLater();
        if (!player_) return;
        const QString address = YtResolver::uriFor(videoId);
        const int http = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (http == 404) {  // nothing is reported for any video with this prefix: nothing to skip
            player_->setSkipRegions(address, {});
            return;
        }
        if (reply->error() != QNetworkReply::NoError) {
            skipRequested_.remove(videoId);  // try again the next time this song comes up
            return;
        }
        const QJsonDocument doc = QJsonDocument::fromJson(reply->readAll());
        std::vector<lyric::core::SkipRegion> regions;
        for (const QJsonValue& entry : doc.array()) {
            const QJsonObject video = entry.toObject();
            if (video.value(QStringLiteral("videoID")).toString() != videoId) continue;
            for (const QJsonValue& value : video.value(QStringLiteral("segments")).toArray()) {
                const QJsonObject segment = value.toObject();
                const QJsonArray span = segment.value(QStringLiteral("segment")).toArray();
                if (span.size() != 2) continue;
                if (segment.value(QStringLiteral("votes")).toInt(0) < 0) continue;       // the community voted it down
                if (segment.value(QStringLiteral("actionType")).toString(QStringLiteral("skip")) != QLatin1String("skip")) continue;
                // A report made for a different cut of the video (another length) would point at the wrong place.
                const double reported = segment.value(QStringLiteral("videoDuration")).toDouble(0.0);
                if (reported > 0.0 && knownSeconds > 0.0 && std::abs(reported - knownSeconds) > std::max(3.0, knownSeconds * 0.02)) continue;
                regions.push_back({span.at(0).toDouble(), span.at(1).toDouble()});
            }
        }
        player_->setSkipRegions(address, regions);
    });
}

// "More like this": when the online list is about to end, YouTube Music's radio for the last song
// is added (the same as pressing "Start radio"), so online listening goes on without ever
// switching to your own library. A diverse fallback search is used if the radio endpoint is empty.
void YouTubeController::extendRadio(const QString& lastAddress) {
    if (!onlineAutoplay() || radioBusy_) return;
    const QString id = YtResolver::idFromUri(lastAddress);
    if (id.isEmpty()) return;
    radioBusy_ = true;
    auto adopt = [this](QList<FeedItem> items) {
        QStringList addresses;
        if (pulse_ && pulse_->radioActive()) {
            // Lyric Pulse: what is already queued or heard is dropped here (cheap, by id); the rest is de-duplicated by
            // recording, scored against the seed and the listener, kept varied and ordered (see PulseController).
            QList<FeedItem> fresh;
            for (const FeedItem& item : items) {
                if (item.videoId.isEmpty() || sessionSeen_.contains(item.videoId)) continue;
                if (player_->wasHeard(YtResolver::uriFor(item.videoId))) continue;
                fresh << item;
            }
            const QList<FeedItem> chosen = pulse_->chooseRadio(fresh, pulse_->config().radioBatchSize);
            for (const FeedItem& item : chosen) {
                const QVariantMap described = describe(item.toVariant());
                addresses << described.value(QStringLiteral("address")).toString();
                sessionSeen_.insert(item.videoId);
                sessionIds_ << item.videoId;
                sessionQuery_[item.videoId] = item.subtitle + QLatin1Char(' ') + item.title;
                const QString artist = artistKeyFor(item);
                if (!artist.isEmpty()) sessionArtist_[item.videoId] = artist;
            }
            return addresses;
        }
        for (const FeedItem& item : items) {
            if (item.videoId.isEmpty() || sessionSeen_.contains(item.videoId) || addresses.size() >= 25) continue;
            if (player_->wasHeard(YtResolver::uriFor(item.videoId))) continue;  // already played in this list
            const QString artist = artistKeyFor(item);
            // Keep the whole generated radio session varied, not just each individual batch.
            // Two tracks per performer preserves a little continuity without becoming an album.
            if (!artist.isEmpty() && sessionArtistCounts_.value(artist) >= 2) continue;
            if (!artist.isEmpty()) ++sessionArtistCounts_[artist];
            const QVariantMap described = describe(item.toVariant());
            addresses << described.value(QStringLiteral("address")).toString();
            sessionSeen_.insert(item.videoId);
            sessionIds_ << item.videoId;
            sessionQuery_[item.videoId] = item.subtitle + QLatin1Char(' ') + item.title;
            if (!artist.isEmpty()) sessionArtist_[item.videoId] = artist;
        }
        return addresses;
    };
    runFlat(QStringLiteral("https://www.youtube.com/watch?v=%1&list=RDAMVM%1").arg(id), 40, QStringLiteral("song"),
            [this, id, adopt](QList<FeedItem> items, QString) {
                QStringList addresses = adopt(items);
                if (!addresses.isEmpty()) {
                    radioBusy_ = false;
                    player_->appendOnline(addresses);
                    prefetch(sessionIdsAfter(id, 1));
                    return;
                }
                // If the radio endpoint is empty, search around the SONG rather than repeating
                // the artist catalogue. Two complementary queries give the merge room to find
                // related performers while the per-artist cap above keeps the queue varied.
                const QString seed = sessionQuery_.value(id).trimmed();
                const QString artistSeed = sessionArtist_.value(id).trimmed();
                if (radioFallbackAttempted_.contains(id) || seed.isEmpty()) {
                    radioBusy_ = false;
                    emit message(tr("Could not find more songs like this one."));
                    return;
                }
                radioFallbackAttempted_.insert(id);
                runFlat(QStringLiteral("ytsearch30:") + seed + QStringLiteral(" similar songs"), 30, QStringLiteral("song"),
                        [this, id, seed, artistSeed, adopt](QList<FeedItem> related, QString) {
                    const QString artistQuery = artistSeed.isEmpty() ? seed : artistSeed;
                    runFlat(QStringLiteral("ytsearch20:") + QStringLiteral("popular songs by artists similar to ") + artistQuery, 20, QStringLiteral("song"),
                            [this, related = std::move(related), adopt](QList<FeedItem> more, QString) mutable {
                        related.append(more);
                        radioBusy_ = false;
                        const QStringList added = adopt(std::move(related));
                        if (!added.isEmpty()) {
                            player_->appendOnline(added);
                            prefetch(sessionIds_.mid(std::max<qsizetype>(0, sessionIds_.size() - added.size()), 2));
                        } else {
                            emit message(tr("Could not find more songs like this one."));
                        }
                    });
                });
            });
}

void YouTubeController::playNext(const QVariantMap& item) {
    if (item.value(QStringLiteral("videoId")).toString().isEmpty()) return;
    player_->playNext(describe(item).value(QStringLiteral("address")).toString());
}

void YouTubeController::addToQueue(const QVariantMap& item) {
    if (item.value(QStringLiteral("videoId")).toString().isEmpty()) return;
    const QString address = describe(item).value(QStringLiteral("address")).toString();
    const QString id = YtResolver::idFromUri(address);
    if (!sessionSeen_.contains(id)) {
        sessionSeen_.insert(id);
        sessionIds_ << id;
    }
    player_->enqueuePaths({address});
    prefetch({id});
    emit message(tr("Added to the queue"));
}

// ============================================================================ albums, playlists, artists

void YouTubeController::openCollection(const QVariantMap& item) {
    const FeedItem f = itemFromVariant(item);
    QString target;
    QString playlistId = f.playlistId;
    if (playlistId.isEmpty() && f.browseId.startsWith(QLatin1String("VL"))) playlistId = f.browseId.mid(2);
    if (f.kind == QLatin1String("artist") && !f.browseId.isEmpty()) {
        target = QStringLiteral("https://music.youtube.com/channel/") + f.browseId;
    } else if (!playlistId.isEmpty()) {
        target = QStringLiteral("https://music.youtube.com/playlist?list=") + playlistId;
    } else if (!f.browseId.isEmpty()) {
        target = QStringLiteral("https://music.youtube.com/browse/") + f.browseId;
    } else {
        emit message(tr("This cannot be opened."));
        return;
    }
    collectionOpen_ = true;
    collectionLoading_ = true;
    collectionTitle_ = f.title;
    collectionSubtitle_ = f.subtitle;
    collectionThumb_ = f.thumb;
    collectionItems_.clear();
    const int serial = ++collectionSerial_;
    emit collectionChanged();
    runFlat(target, 200, QStringLiteral("song"), [this, serial](QList<FeedItem> items, QString error) {
        if (serial != collectionSerial_) return;
        collectionLoading_ = false;
        for (const FeedItem& i : items) collectionItems_ << i.toVariant();
        if (!error.isEmpty() && items.isEmpty()) emit message(error);
        emit collectionChanged();
    });
}

void YouTubeController::closeCollection() {
    ++collectionSerial_;
    collectionOpen_ = false;
    collectionLoading_ = false;
    collectionItems_.clear();
    emit collectionChanged();
}

// ============================================================================ downloads

DownloadRequest YouTubeController::requestFrom(const QVariantMap& o) const {
    DownloadRequest r;
    r.kind = o.value(QStringLiteral("kind"), QStringLiteral("audio")).toString() == QLatin1String("video") ? QStringLiteral("video") : QStringLiteral("audio");
    static const QStringList audioFormats = {QStringLiteral("opus"), QStringLiteral("m4a"), QStringLiteral("mp3"), QStringLiteral("flac"),
                                             QStringLiteral("wav"), QStringLiteral("vorbis"), QStringLiteral("aac"), QStringLiteral("alac")};
    const QString format = o.value(QStringLiteral("format"), QStringLiteral("opus")).toString();
    r.format = audioFormats.contains(format) ? format : QStringLiteral("opus");
    const QString quality = o.value(QStringLiteral("quality"), QStringLiteral("best")).toString();
    r.quality = (quality == QLatin1String("best") || QRegularExpression(QStringLiteral("^\\d{2,3}$")).match(quality).hasMatch()) ? quality : QStringLiteral("best");
    r.height = std::clamp(o.value(QStringLiteral("height"), 0).toInt(), 0, 4320);
    const QString container = o.value(QStringLiteral("container"), QStringLiteral("mkv")).toString();
    r.container = (container == QLatin1String("mp4") || container == QLatin1String("webm")) ? container : QStringLiteral("mkv");
    return r;
}

QStringList YouTubeController::buildDownloadArgs(const QString& videoId, const DownloadRequest& r, const QString& outputDir, const QString& ffmpegPath) {
    QStringList a = {QStringLiteral("--no-playlist"), QStringLiteral("--newline"), QStringLiteral("--no-simulate"),
                     QStringLiteral("--concurrent-fragments"), QStringLiteral("4"),
                     QStringLiteral("--progress-template"),
                     QStringLiteral("download:LYRICP %(progress.downloaded_bytes|0)s %(progress.total_bytes|0)s %(progress.total_bytes_estimate|0)s %(progress.speed|0)s %(progress.eta|0)s"),
                     QStringLiteral("--print"), QStringLiteral("after_move:LYRICFILE %(filepath)s"),
                     QStringLiteral("--embed-metadata"),
                     QStringLiteral("-o"), QDir(outputDir).filePath(QStringLiteral("%(title)s [%(id)s].%(ext)s"))};
    if (!ffmpegPath.isEmpty()) a << QStringLiteral("--ffmpeg-location") << ffmpegPath;
    if (r.kind == QLatin1String("video")) {
        a << QStringLiteral("-f");
        a << (r.height > 0 ? QStringLiteral("bv*[height<=%1]+ba/b[height<=%1]/bv*+ba/b").arg(r.height) : QStringLiteral("bv*+ba/b"));
        a << QStringLiteral("--merge-output-format") << r.container << QStringLiteral("--embed-thumbnail") << QStringLiteral("--convert-thumbnails")
          << QStringLiteral("jpg");
    } else {
        a << QStringLiteral("-f") << QStringLiteral("bestaudio/best") << QStringLiteral("-x") << QStringLiteral("--audio-format") << r.format;
        const bool lossy = (r.format == QLatin1String("mp3") || r.format == QLatin1String("aac") || r.format == QLatin1String("vorbis"));
        if (lossy) {
            a << QStringLiteral("--audio-quality") << (r.quality == QLatin1String("best") ? QStringLiteral("0") : r.quality + QLatin1Char('K'));
        }
        if (r.format != QLatin1String("wav")) {
            a << QStringLiteral("--embed-thumbnail") << QStringLiteral("--convert-thumbnails") << QStringLiteral("jpg");
        }
    }
    a << QStringLiteral("https://www.youtube.com/watch?v=") + videoId;
    return a;
}

YouTubeController::Job* YouTubeController::findJob(int id) {
    for (Job& j : jobs_) {
        if (j.id == id) return &j;
    }
    return nullptr;
}

int YouTubeController::activeDownloads() const {
    int n = 0;
    for (const Job& j : jobs_) n += (j.state == QLatin1String("queued") || j.state == QLatin1String("running") || j.state == QLatin1String("converting"));
    return n;
}

int YouTubeController::addJob(const QVariantMap& item, const DownloadRequest& request) {
    Job job;
    job.id = nextJobId_++;
    job.videoId = item.value(QStringLiteral("videoId")).toString();
    job.title = item.value(QStringLiteral("title")).toString();
    job.artist = item.value(QStringLiteral("subtitle")).toString();
    job.thumb = item.value(QStringLiteral("thumb")).toString();
    job.request = request;
    job.streamCount = request.kind == QLatin1String("video") ? 2 : 1;
    jobs_.append(job);
    return job.id;
}

void YouTubeController::download(const QVariantMap& item, const QVariantMap& options) {
    if (item.value(QStringLiteral("videoId")).toString().isEmpty()) {
        emit message(tr("This cannot be downloaded (it is not a single song or video)."));
        return;
    }
    if (!ytdlp_.available()) {
        emit message(tr("yt-dlp was not found. Install it from Settings."));
        return;
    }
    addJob(item, requestFrom(options));
    emit message(tr("Added to downloads"));
    publishDownloads();
    pumpDownloads();
}

void YouTubeController::downloadAll(const QVariantList& items, const QVariantMap& options) {
    if (!ytdlp_.available()) {
        emit message(tr("yt-dlp was not found. Install it from Settings."));
        return;
    }
    int added = 0;
    const DownloadRequest request = requestFrom(options);
    for (const QVariant& v : items) {
        const QVariantMap item = v.toMap();
        if (item.value(QStringLiteral("videoId")).toString().isEmpty()) continue;
        addJob(item, request);
        ++added;
    }
    emit message(added > 0 ? tr("Added %n item(s) to downloads", "", added) : tr("Nothing here can be downloaded."));
    publishDownloads();
    pumpDownloads();
}

void YouTubeController::ensureLibraryFolders() {
    if (foldersEnsured_) return;
    foldersEnsured_ = true;
    const QString root = downloadFolder();
    const QString videos = QDir(root).filePath(QStringLiteral("Videos"));
    QDir().mkpath(root);
    QDir().mkpath(videos);
    auto sameFolder = [](const QStringList& list, const QString& folder) {
        const QString wanted = QDir::cleanPath(folder).toLower();
        return std::any_of(list.begin(), list.end(), [&](const QString& f) { return QDir::cleanPath(f).toLower() == wanted; });
    };
    if (library_ && !sameFolder(library_->folders(), root)) library_->addFolder(QUrl::fromLocalFile(root));
    if (series_ && !sameFolder(series_->folders(), videos)) series_->addFolderPath(videos);
}

void YouTubeController::pumpDownloads() {
    int running = 0;
    for (const Job& j : jobs_) running += (j.state == QLatin1String("running") || j.state == QLatin1String("converting"));
    for (Job& job : jobs_) {
        if (running >= 2) break;
        if (job.state != QLatin1String("queued")) continue;
        startJob(job);
        ++running;
    }
    emit downloadsChanged();
}

void YouTubeController::startJob(Job& job) {
    ensureLibraryFolders();
    const QString root = downloadFolder();
    const QString dir = job.request.kind == QLatin1String("video") ? QDir(root).filePath(QStringLiteral("Videos")) : root;
    QDir().mkpath(dir);
    job.state = QStringLiteral("running");
    job.progress = 0;
    job.stream = 0;
    job.stderrText.clear();
    const int id = job.id;
    job.process = ytdlp_.makeProcess(buildDownloadArgs(job.videoId, job.request, dir, ytdlp_.ffmpeg()), this);
    connect(job.process, &QProcess::readyReadStandardOutput, this, [this, id] { onJobOutput(id); });
    connect(job.process, &QProcess::readyReadStandardError, this, [this, id] {
        if (Job* j = findJob(id); j && j->process) appendBounded(j->stderrText, QString::fromUtf8(j->process->readAllStandardError()));
    });
    connect(job.process, &QProcess::finished, this, [this, id](int code, QProcess::ExitStatus st) { onJobFinished(id, code, st); });
    connect(job.process, &QProcess::errorOccurred, this, [this, id](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart) return;
        if (Job* j = findJob(id)) {
            j->state = QStringLiteral("failed");
            j->error = tr("yt-dlp could not be started.");
            j->process->deleteLater();
            j->process = nullptr;
            publishDownloads();
            pumpDownloads();
        }
    });
    job.process->start();
    publishDownloads();
}

void YouTubeController::onJobOutput(int id) {
    Job* job = findJob(id);
    if (!job || !job->process) return;
    const QString text = QString::fromUtf8(job->process->readAllStandardOutput());
    for (const QString& rawLine : text.split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
        const QString line = rawLine.trimmed();
        if (line.startsWith(QLatin1String("LYRICP "))) {
            const QStringList f = line.split(QLatin1Char(' '), Qt::SkipEmptyParts);
            if (f.size() >= 6) {
                const double done = f[1].toDouble();
                double total = f[2].toDouble();
                if (total <= 0) total = f[3].toDouble();
                const double fraction = total > 0 ? std::clamp(done / total, 0.0, 1.0) : 0.0;
                const int stream = std::max(job->stream, 1);
                job->progress = std::min(0.99, ((stream - 1) + fraction) / std::max(job->streamCount, stream));
                job->speed = f[4].toDouble();
                job->eta = f[5].toDouble();
                if (job->state == QLatin1String("converting")) job->state = QStringLiteral("running");
            }
        } else if (line.startsWith(QLatin1String("LYRICFILE "))) {
            job->path = QDir::toNativeSeparators(line.mid(10).trimmed());
        } else if (line.startsWith(QLatin1String("[download] Destination:"))) {
            ++job->stream;
        } else if (line.startsWith(QLatin1String("[ExtractAudio]")) || line.startsWith(QLatin1String("[Merger]")) ||
                   line.startsWith(QLatin1String("[VideoRemuxer]")) || line.startsWith(QLatin1String("[EmbedThumbnail]")) ||
                   line.startsWith(QLatin1String("[Metadata]")) || line.startsWith(QLatin1String("[FixupM4a]"))) {
            job->state = QStringLiteral("converting");
            job->progress = 0.99;
            job->speed = 0;
            job->eta = 0;
        }
    }
    publishDirty_ = true;
    if (!publishTimer_.isActive()) publishTimer_.start();
}

void YouTubeController::onJobFinished(int id, int exitCode, QProcess::ExitStatus status) {
    Job* job = findJob(id);
    if (!job) return;
    if (job->process) {
        appendBounded(job->stderrText, QString::fromUtf8(job->process->readAllStandardError()));
        const QString rest = QString::fromUtf8(job->process->readAllStandardOutput());
        for (const QString& l : rest.split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
            if (l.startsWith(QLatin1String("LYRICFILE "))) job->path = QDir::toNativeSeparators(l.mid(10).trimmed());
        }
        job->process->deleteLater();
        job->process = nullptr;
    }
    if (job->state != QLatin1String("canceled")) {
        if (status == QProcess::NormalExit && exitCode == 0) {
            job->state = QStringLiteral("done");
            job->progress = 1;
            job->speed = job->eta = 0;
            emit downloadFinished(job->title, job->path);
            emit message(tr("Downloaded: %1").arg(job->title));
            if (job->request.kind == QLatin1String("video")) {
                if (series_) QTimer::singleShot(1200, series_, [s = QPointer<SeriesController>(series_)] { if (s) s->rescan(); });
            } else if (library_) {
                QTimer::singleShot(1200, library_, [l = QPointer<LibraryController>(library_)] { if (l) l->rescan(); });
            }
        } else {
            job->state = QStringLiteral("failed");
            job->error = YtDlp::friendlyError(job->stderrText, tr("The download failed."));
        }
    }
    publishDownloads();
    pumpDownloads();
}

void YouTubeController::cancelDownload(int id) {
    Job* job = findJob(id);
    if (!job) return;
    if (job->state == QLatin1String("queued")) {
        job->state = QStringLiteral("canceled");
    } else if (job->process) {
        job->state = QStringLiteral("canceled");
        job->process->kill();
    }
    publishDownloads();
}

void YouTubeController::retryDownload(int id) {
    Job* job = findJob(id);
    if (!job || (job->state != QLatin1String("failed") && job->state != QLatin1String("canceled"))) return;
    job->state = QStringLiteral("queued");
    job->error.clear();
    job->progress = 0;
    publishDownloads();
    pumpDownloads();
}

void YouTubeController::removeDownload(int id) {
    Job* job = findJob(id);
    if (!job) return;
    if (job->process) {
        job->state = QStringLiteral("canceled");
        job->process->disconnect(this);
        job->process->kill();
        job->process->deleteLater();
        job->process = nullptr;
    }
    jobs_.removeIf([id](const Job& j) { return j.id == id; });
    publishDownloads();
    pumpDownloads();
}

void YouTubeController::clearFinishedDownloads() {
    jobs_.removeIf([](const Job& j) { return j.state == QLatin1String("done") || j.state == QLatin1String("failed") || j.state == QLatin1String("canceled"); });
    publishDownloads();
}

void YouTubeController::openDownloadsFolder() {
    const QString root = downloadFolder();
    QDir().mkpath(root);
    QDesktopServices::openUrl(QUrl::fromLocalFile(root));
}

void YouTubeController::showInFolder(int id) {
    const Job* job = findJob(id);
    if (!job) return;
    const QString folder = job->path.isEmpty() ? downloadFolder() : QFileInfo(job->path).absolutePath();
    QDesktopServices::openUrl(QUrl::fromLocalFile(folder));
}

void YouTubeController::publishDownloads() {
    QVector<QVariantMap> rows;
    for (const Job& j : std::as_const(jobs_)) {
        QString detail;
        if (j.state == QLatin1String("queued")) detail = tr("Waiting");
        else if (j.state == QLatin1String("running")) detail = QStringList{sizeText(j.speed), etaText(j.eta)}.join(QStringLiteral("  \u2022  ")).trimmed();
        else if (j.state == QLatin1String("converting")) detail = tr("Converting and tagging...");
        else if (j.state == QLatin1String("done")) detail = tr("Saved");
        else if (j.state == QLatin1String("canceled")) detail = tr("Canceled");
        else detail = j.error;
        const QString label = j.request.kind == QLatin1String("video")
            ? tr("Video  \u2022  %1  \u2022  %2").arg(j.request.height > 0 ? QStringLiteral("%1p").arg(j.request.height) : tr("Best"), j.request.container.toUpper())
            : tr("Audio  \u2022  %1%2").arg(j.request.format.toUpper(),
                                          (j.request.quality != QLatin1String("best") &&
                                           (j.request.format == QLatin1String("mp3") || j.request.format == QLatin1String("aac") || j.request.format == QLatin1String("vorbis")))
                                              ? QStringLiteral("  \u2022  %1K").arg(j.request.quality) : QString());
        QVariantMap row;
        row[QStringLiteral("id")] = j.id;
        row[QStringLiteral("title")] = j.title;
        row[QStringLiteral("subtitle")] = j.artist;
        row[QStringLiteral("thumb")] = j.thumb;
        row[QStringLiteral("state")] = j.state;
        row[QStringLiteral("progress")] = j.progress;
        row[QStringLiteral("detail")] = detail;
        row[QStringLiteral("path")] = j.path;
        row[QStringLiteral("label")] = label;
        row[QStringLiteral("kind")] = j.request.kind;
        rows.push_back(row);
    }
    downloads_->setRows(std::move(rows));
    emit downloadsChanged();
}

// ============================================================================ the programs

QString YouTubeController::expectedExeName() const {
#ifdef Q_OS_WIN
    return QStringLiteral("yt-dlp.exe");
#else
    return QStringLiteral("yt-dlp");
#endif
}

void YouTubeController::queryVersion() {
    if (!ytdlp_.available()) {
        extractorVersion_.clear();
        return;
    }
    QProcess* p = ytdlp_.makeProcess({QStringLiteral("--version")}, this);
    connect(p, &QProcess::finished, this, [this, p] {
        extractorVersion_ = QString::fromUtf8(p->readAllStandardOutput()).trimmed();
        p->deleteLater();
        emit toolsChanged();
    });
    connect(p, &QProcess::errorOccurred, p, [p](QProcess::ProcessError) { p->deleteLater(); });
    p->start();
}

void YouTubeController::checkTools() {
    queryVersion();
    emit toolsChanged();
}

void YouTubeController::startToolDownload(const QString& url, const QString& destination) {
    toolBusy_ = true;
    toolStatus_ = tr("Downloading yt-dlp...");
    emit toolsChanged();
    QNetworkRequest request{QUrl(url)};
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    request.setTransferTimeout(60000);
    QNetworkReply* reply = network_.get(request);
    connect(reply, &QNetworkReply::downloadProgress, this, [this](qint64 got, qint64 total) {
        toolStatus_ = total > 0 ? tr("Downloading yt-dlp... %1%").arg(static_cast<int>(100.0 * got / total)) : tr("Downloading yt-dlp...");
        emit toolsChanged();
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, destination] {
        reply->deleteLater();
        toolBusy_ = false;
        if (reply->error() != QNetworkReply::NoError) {
            toolStatus_ = tr("Could not download yt-dlp: %1").arg(reply->errorString());
            emit toolsChanged();
            return;
        }
        const QByteArray data = reply->readAll();
        QDir().mkpath(QFileInfo(destination).absolutePath());
        const QString temp = destination + QStringLiteral(".download");
        QFile f(temp);
        if (data.size() < 100000 || !f.open(QIODevice::WriteOnly)) {
            toolStatus_ = tr("The download was incomplete.");
            emit toolsChanged();
            return;
        }
        f.write(data);
        f.close();
        QFile::remove(destination);
        if (!QFile::rename(temp, destination)) {
            toolStatus_ = tr("Could not save yt-dlp to %1").arg(utf8Path(destination));
            emit toolsChanged();
            return;
        }
        QFile::setPermissions(destination, QFile::permissions(destination) | QFileDevice::ExeOwner | QFileDevice::ExeUser | QFileDevice::ExeGroup);
        toolStatus_ = tr("yt-dlp is installed.");
        refreshHelpers(true);
        queryVersion();
        emit toolsChanged();
    });
}

// "Test online features": checks, one by one, what streaming and pictures need, with timings, and
// writes a report that can be read or pasted. Runs on a worker thread; the network is real.
void YouTubeController::diagnose() {
    if (diagnosing_) return;
    diagnosing_ = true;
    diagnosticReport_ = tr("Testing...");
    emit diagnosticsChanged();
    const bool haveYtdlp = ytdlp_.available();
    const QString ytdlpPath = ytdlp_.executable(), ffmpegPath = ytdlp_.ffmpeg(), version = extractorVersion_;
    prefetchPool_.start([self = QPointer<YouTubeController>(this), resolver = resolver_, haveYtdlp, ytdlpPath, ffmpegPath, version] {
        QStringList lines;
        auto ok = [&](const QString& s) { lines << QStringLiteral("OK       ") + s; };
        auto bad = [&](const QString& s) { lines << QStringLiteral("PROBLEM  ") + s; };
        haveYtdlp ? ok(QStringLiteral("yt-dlp %1 (%2)").arg(version.isEmpty() ? QStringLiteral("version unknown") : version, ytdlpPath))
                  : bad(QStringLiteral("yt-dlp was not found"));
        ffmpegPath.isEmpty() ? bad(QStringLiteral("ffmpeg was not found (downloads cannot convert, merge or add cover art)")) : ok(QStringLiteral("ffmpeg (%1)").arg(ffmpegPath));
        lyric::core::HttpInputStream::httpsAvailable() ? ok(QStringLiteral("this FFmpeg can open https addresses"))
                                                        : bad(QStringLiteral("this FFmpeg cannot open https addresses: streaming and web pictures will not work"));

        // A picture, the way the cards load it.
        {
            QElapsedTimer t;
            t.start();
            std::string error;
            const auto bytes = lyric::core::HttpInputStream::fetchAll("https://i.ytimg.com/vi/dQw4w9WgXcQ/mqdefault.jpg", 4 * 1024 * 1024, 10, &error);
            const QImage image = QImage::fromData(QByteArray(reinterpret_cast<const char*>(bytes.data()), static_cast<qsizetype>(bytes.size())));
            if (image.isNull()) bad(QStringLiteral("a picture could not be loaded (%1)").arg(bytes.empty() ? QString::fromStdString(error) : QStringLiteral("it downloaded but Qt cannot read it")));
            else ok(QStringLiteral("a picture loaded (%1x%2 in %3 s)").arg(image.width()).arg(image.height()).arg(t.elapsed() / 1000.0, 0, 'f', 1));
        }
        if (auto* helper = resolver->workers()) {
            helper->state() == YtWorkerPool::State::Ready ? ok(QStringLiteral("the yt-dlp helper is running (%1)").arg(helper->detail()))
                                                          : bad(QStringLiteral("the yt-dlp helper is not in use (%1): songs are looked up the slow way").arg(helper->detail().isEmpty() ? QStringLiteral("still starting") : helper->detail()));
        }
        // Looking up a song, then connecting to it.
        if (haveYtdlp) {
            const QString testId = QStringLiteral("dQw4w9WgXcQ");
            resolver->forget(testId);
            QElapsedTimer t;
            t.start();
            QString error;
            const auto stream = resolver->resolve(testId, &error);
            if (!stream) {
                bad(QStringLiteral("looking up a song failed: %1").arg(error));
            } else {
                ok(QStringLiteral("looked up a song in %1 s (%2, %3 kbps)").arg(t.elapsed() / 1000.0, 0, 'f', 1).arg(stream->codec).arg(static_cast<int>(stream->bitrateKbps)));
                // The same again: with the helper loaded this is the time every later song takes.
                resolver->forget(testId);
                QElapsedTimer again;
                again.start();
                QString againError;
                if (resolver->resolve(testId, &againError)) ok(QStringLiteral("looked the song up again in %1 s (what the next songs cost)").arg(again.elapsed() / 1000.0, 0, 'f', 1));
                else bad(QStringLiteral("the second look-up failed: %1").arg(againError));
                lyric::core::HttpInputStream::Options o;
                o.url = stream->url.toStdString();
                o.userAgent = stream->userAgent.toStdString();
                for (const auto& h : stream->headers) o.headers.emplace_back(h.first.toStdString(), h.second.toStdString());
                o.length = stream->length;
                o.firstChunkBytes = 256 * 1024;
                QElapsedTimer t2;
                t2.start();
                std::string streamError;
                auto input = lyric::core::HttpInputStream::open(o, &streamError);
                if (!input) {
                    bad(QStringLiteral("connecting to the song failed: %1").arg(QString::fromStdString(streamError)));
                } else {
                    std::vector<std::uint8_t> buffer(64 * 1024);
                    const std::size_t got = input->read(buffer.data(), buffer.size());
                    got > 0 ? ok(QStringLiteral("the first 64 KB of the song arrived in %1 s").arg(t2.elapsed() / 1000.0, 0, 'f', 1))
                            : bad(QStringLiteral("connected, but no data came"));
                }
            }
        }
        const QString report = lines.join(QLatin1Char('\n'));
        if (self) QMetaObject::invokeMethod(self.data(), [self, report] {
            if (!self) return;
            self->diagnosticReport_ = report;
            self->diagnosing_ = false;
            emit self->diagnosticsChanged();
        }, Qt::QueuedConnection);
    });
}

void YouTubeController::installExtractor() {
    if (toolBusy_) return;
#ifdef Q_OS_WIN
    const QString url = QStringLiteral("https://github.com/yt-dlp/yt-dlp/releases/latest/download/yt-dlp.exe");
#else
    const QString url = QStringLiteral("https://github.com/yt-dlp/yt-dlp/releases/latest/download/yt-dlp_linux");
#endif
    startToolDownload(url, QDir(YtDlp::toolsDir()).filePath(expectedExeName()));
}

void YouTubeController::updateExtractor() {
    if (toolBusy_) return;
    if (!ytdlp_.available()) {
        installExtractor();
        return;
    }
    toolBusy_ = true;
    toolStatus_ = tr("Updating yt-dlp...");
    emit toolsChanged();
    QProcess* p = ytdlp_.makeProcess({QStringLiteral("-U")}, this);
    connect(p, &QProcess::finished, this, [this, p](int code) {
        const QString out = QString::fromUtf8(p->readAllStandardOutput()).trimmed();
        const QString err = QString::fromUtf8(p->readAllStandardError()).trimmed();
        p->deleteLater();
        toolBusy_ = false;
        const QString last = (out.isEmpty() ? err : out).split(QLatin1Char('\n')).last().trimmed();
        toolStatus_ = code == 0 ? (last.isEmpty() ? tr("yt-dlp is up to date.") : last) : tr("Could not update: %1").arg(last.isEmpty() ? tr("see the program that installed it") : last);
        if (code == 0) refreshHelpers(true);  // the helpers still run the old yt-dlp until they restart
        queryVersion();
        emit toolsChanged();
    });
    p->start();
}

} // namespace lyric::ui
