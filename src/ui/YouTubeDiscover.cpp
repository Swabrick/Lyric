// The Discover screen's personal shelves: planned from what the listener plays (core::planDiscover) and filled by
// searches. Every refresh plans a different screen and avoids what the last ones showed.

#include "YouTubeController.hpp"

#include "PlayerController.hpp"

#include <QDateTime>
#include <QHash>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QNetworkReply>
#include <QRandomGenerator>
#include <QSaveFile>

#include <algorithm>
#include <memory>
#include <random>

namespace lyric::ui {

namespace {

constexpr const char* kMusicHost = "https://music.youtube.com";

QString regionCode() {
    const QStringList parts = QLocale::system().name().split(QLatin1Char('_'));
    return parts.size() > 1 ? parts[1] : QStringLiteral("US");
}

QString languageCode() {
    const QString language = QLocale::system().name().section(QLatin1Char('_'), 0, 0);
    return language.isEmpty() ? QStringLiteral("en") : language;
}

constexpr int kMaxSeenIds = 900;
constexpr int kMaxSeenQueries = 120;
constexpr qint64 kSearchCacheSeconds = 15 * 60;

QString keyOf(const FeedItem& item) {
    if (!item.videoId.isEmpty()) return QStringLiteral("v:") + item.videoId;
    if (!item.browseId.isEmpty()) return QStringLiteral("b:") + item.browseId;
    if (!item.playlistId.isEmpty()) return QStringLiteral("p:") + item.playlistId;
    return QStringLiteral("t:") + item.title;
}

int sectionRank(const QString& title) {
    const QString t = title.toLower();
    if (t.contains(QLatin1String("song")) || t.contains(QLatin1String("top result"))) return 0;
    if (t.contains(QLatin1String("video"))) return 1;
    if (t.contains(QLatin1String("album")) || t.contains(QLatin1String("single"))) return 2;
    if (t.contains(QLatin1String("artist"))) return 3;
    return 4;
}

}  // namespace

// ---------------------------------------------------------------- remembering what was shown

void YouTubeController::loadDiscoverMemory() {
    QFile file(QDir(cacheDir_).filePath(QStringLiteral("discover_seen.json")));
    if (!file.open(QIODevice::ReadOnly)) return;
    const QJsonObject o = QJsonDocument::fromJson(file.readAll()).object();
    for (const QJsonValue& v : o.value(QLatin1String("ids")).toArray()) seenIds_ << v.toString();
    for (const QJsonValue& v : o.value(QLatin1String("queries")).toArray()) seenQueries_ << v.toString();
}

void YouTubeController::saveDiscoverMemory() {
    while (seenIds_.size() > kMaxSeenIds) seenIds_.removeFirst();
    while (seenQueries_.size() > kMaxSeenQueries) seenQueries_.removeFirst();
    QSaveFile file(QDir(cacheDir_).filePath(QStringLiteral("discover_seen.json")));
    if (!file.open(QIODevice::WriteOnly)) return;
    file.write(QJsonDocument(QJsonObject{{QStringLiteral("ids"), QJsonArray::fromStringList(seenIds_)},
                                         {QStringLiteral("queries"), QJsonArray::fromStringList(seenQueries_)}}).toJson(QJsonDocument::Compact));
    file.commit();
}

// ---------------------------------------------------------------- searching

void YouTubeController::searchOnline(const QString& query, int maxItems, std::function<void(QList<FeedItem>)> done) {
    const QString key = query.trimmed().toLower();
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    const auto cached = searchCache_.constFind(key);
    if (cached != searchCache_.constEnd() && now - cached->first < kSearchCacheSeconds) {
        done(cached->second);
        return;
    }
    // The direct way: one request to YouTube Music's search, answered in well under a second.
    QNetworkReply* reply = post(QString::fromLatin1(kMusicHost), YtFeed::musicSearchRequest(query.trimmed(), languageCode(), regionCode()),
                                QStringLiteral("/youtubei/v1/search?prettyPrint=false"), QString::fromLatin1(YtFeed::kMusicClientName),
                                QString::fromLatin1(YtFeed::kMusicClientVersion));
    connect(reply, &QNetworkReply::finished, this, [this, reply, key, query, maxItems, done] {
        reply->deleteLater();
        QList<FeedItem> items;
        if (reply->error() == QNetworkReply::NoError) {
            const QJsonDocument doc = QJsonDocument::fromJson(reply->readAll());
            if (doc.isObject()) {
                QList<FeedSection> sections = YtFeed::parseMusicSearch(doc.object()).sections;
                std::stable_sort(sections.begin(), sections.end(), [](const FeedSection& a, const FeedSection& b) { return sectionRank(a.title) < sectionRank(b.title); });
                QSet<QString> seen;
                for (const FeedSection& s : sections) {
                    for (const FeedItem& item : s.items) {
                        if (seen.contains(keyOf(item))) continue;
                        seen.insert(keyOf(item));
                        items << item;
                    }
                }
            }
        }
        if (!items.isEmpty()) {
            searchCache_[key] = {QDateTime::currentSecsSinceEpoch(), items};
            done(items);
            return;
        }
        // Not in a shape we can read (or no answer): the slower way, through yt-dlp.
        runFlat(QStringLiteral("ytsearch%1:").arg(maxItems) + query.trimmed(), maxItems, QStringLiteral("video"), [this, key, done](QList<FeedItem> flat, QString) {
            if (!flat.isEmpty()) searchCache_[key] = {QDateTime::currentSecsSinceEpoch(), flat};
            done(flat);
        });
    });
}

void YouTubeController::searchMedia(const QString& query, const QString& mode, int maxItems, std::function<void(QList<FeedItem>)> done) {
    const QString trimmed = query.trimmed();
    const bool videos = mode == QLatin1String("video");
    const QString key = (videos ? QStringLiteral("video|") : QStringLiteral("music|")) + trimmed.toLower();
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    const auto cached = searchCache_.constFind(key);
    if (cached != searchCache_.constEnd() && now - cached->first < kSearchCacheSeconds) {
        done(cached->second);
        return;
    }
    auto finish = [this, key, done](QList<FeedItem> items) {
        if (!items.isEmpty()) searchCache_[key] = {QDateTime::currentSecsSinceEpoch(), items};
        done(items);
    };

    // The last resort for both modes: yt-dlp's own search. Its answers are plain videos; in the music search they
    // are still played as audio only (the Discover screen never opens the video screen from the music search).
    auto viaYtDlp = [this, trimmed, maxItems, finish, videos](QString) {
        runFlat(QStringLiteral("ytsearch%1:").arg(maxItems) + trimmed, maxItems, QStringLiteral("video"),
                [finish, videos](QList<FeedItem> flat, QString) {
                    if (!videos) {
                        for (FeedItem& item : flat) {
                            if (item.kind == QLatin1String("video")) item.kind = QStringLiteral("song");  // heard, not watched
                        }
                    }
                    finish(flat);
                });
    };

    if (videos) {
        QNetworkReply* reply = post(QStringLiteral("https://www.youtube.com"),
                                    YtFeed::webSearchRequest(trimmed, languageCode(), regionCode()),
                                    QStringLiteral("/youtubei/v1/search?prettyPrint=false"),
                                    QString::fromLatin1(YtFeed::kWebClientName), QString::fromLatin1(YtFeed::kWebClientVersion));
        connect(reply, &QNetworkReply::finished, this, [this, reply, finish, viaYtDlp] {
            reply->deleteLater();
            QList<FeedItem> items;
            if (reply->error() == QNetworkReply::NoError) {
                const QJsonDocument doc = QJsonDocument::fromJson(reply->readAll());
                if (doc.isObject()) {
                    for (const FeedSection& s : YtFeed::parseWebSearch(doc.object()).sections) items << s.items;
                }
            }
            if (!items.isEmpty()) finish(items);
            else viaYtDlp(QString());
        });
        return;
    }

    // Music: ask for songs only, then for everything and keep what is not a plain video, then yt-dlp.
    auto parse = [](QNetworkReply* reply, bool songsOnly) {
        QList<FeedItem> items;
        if (reply->error() != QNetworkReply::NoError) return items;
        const QJsonDocument doc = QJsonDocument::fromJson(reply->readAll());
        if (!doc.isObject()) return items;
        QList<FeedSection> sections = YtFeed::parseMusicSearch(doc.object()).sections;
        std::stable_sort(sections.begin(), sections.end(), [](const FeedSection& a, const FeedSection& b) { return sectionRank(a.title) < sectionRank(b.title); });
        QSet<QString> seen;
        for (const FeedSection& s : sections) {
            for (const FeedItem& item : s.items) {
                if (item.kind == QLatin1String("video")) continue;                  // audio only: no video results
                if (songsOnly && item.kind != QLatin1String("song")) continue;
                if (seen.contains(keyOf(item))) continue;
                seen.insert(keyOf(item));
                items << item;
            }
        }
        return items;
    };
    auto askMusic = [this](const QString& text, const QString& params) {
        return post(QString::fromLatin1(kMusicHost), YtFeed::musicSearchRequest(text, languageCode(), regionCode(), params),
                    QStringLiteral("/youtubei/v1/search?prettyPrint=false"), QString::fromLatin1(YtFeed::kMusicClientName),
                    QString::fromLatin1(YtFeed::kMusicClientVersion));
    };
    QNetworkReply* first = askMusic(trimmed, YtFeed::musicSongsFilter());
    connect(first, &QNetworkReply::finished, this, [this, first, trimmed, finish, viaYtDlp, parse, askMusic] {
        first->deleteLater();
        const QList<FeedItem> songs = parse(first, true);
        if (!songs.isEmpty()) {
            finish(songs);
            return;
        }
        QNetworkReply* second = askMusic(trimmed, QString());
        connect(second, &QNetworkReply::finished, this, [second, finish, viaYtDlp, parse] {
            second->deleteLater();
            const QList<FeedItem> any = parse(second, false);
            if (!any.isEmpty()) finish(any);
            else viaYtDlp(QString());
        });
    });
}

// ---------------------------------------------------------------- shelves

QVariantList YouTubeController::pickForShelf(const QList<FeedItem>& items, const lyric::core::SectionPlan& plan) const {
    const QString wanted = QString::fromStdString(plan.kind);
    const QString anchor = QString::fromStdString(plan.tag).trimmed().toLower();
    QList<const FeedItem*> fresh, repeats;
    QSet<QString> used;
    QHash<QString, int> artistCounts;
    for (const FeedItem& item : items) {
        const bool song = item.kind == QLatin1String("song") || item.kind == QLatin1String("video");
        if (wanted == QLatin1String("songs") && !(song && item.playable())) continue;
        if (wanted == QLatin1String("artists") && (item.kind != QLatin1String("artist") || item.title.trimmed().toLower() == anchor)) continue;
        if (wanted == QLatin1String("albums") && item.kind != QLatin1String("album")) continue;
        if (wanted == QLatin1String("playlists") && item.kind != QLatin1String("playlist")) continue;
        if (player_ && !player_->allowExplicit() && item.explicitContent) continue;
        if (used.contains(keyOf(item))) continue;
        const QString artist = item.subtitle.section(QChar(0x2022), 0, 0).trimmed().toLower();
        if (!artist.isEmpty() && artistCounts.value(artist) >= 2) continue;
        used.insert(keyOf(item));
        if (!artist.isEmpty()) ++artistCounts[artist];
        (seenIds_.contains(keyOf(item)) ? repeats : fresh).append(&item);
    }
    QVariantList out;
    const int limit = static_cast<int>(plan.maxItems);
    for (const FeedItem* item : fresh) {
        if (out.size() >= limit) break;
        out << item->toVariant();
    }
    // Only when there is not enough that is new, shelves are topped up with what was shown before.
    for (const FeedItem* item : repeats) {
        if (out.size() >= std::min(limit, 6)) break;
        out << item->toVariant();
    }
    return out;
}

void YouTubeController::runPlan(const lyric::core::SectionPlan& plan, std::function<void(QVariantMap)> done) {
    const QString title = QString::fromStdString(plan.title);
    const QString subtitle = QString::fromStdString(plan.subtitle);
    const QString kind = QString::fromStdString(plan.kind);
    const QString genre = QString::fromStdString(plan.tag);
    const QString planId = QString::fromStdString(plan.id);
    auto shelf = [planId, title, subtitle, kind, genre](const QVariantList& items) {
        QVariantMap m;
        m[QStringLiteral("id")] = planId;
        m[QStringLiteral("title")] = title;
        m[QStringLiteral("subtitle")] = subtitle;
        m[QStringLiteral("source")] = QStringLiteral("music");
        m[QStringLiteral("kind")] = kind;
        QVariantList withGenre;
        for (const QVariant& v : items) {
            QVariantMap item = v.toMap();
            if (kind == QLatin1String("songs") && !genre.isEmpty()) item[QStringLiteral("genre")] = genre;  // learned if the song is played
            withGenre << item;
        }
        m[QStringLiteral("items")] = withGenre;
        return m;
    };

    if (plan.kind == "recents") {
        QVariantList items;
        if (player_) {
            for (const lyric::core::PlayRecord& r : player_->listening().recents(24)) {
                if (r.id.rfind("yt://", 0) != 0) continue;
                const QString id = QString::fromStdString(r.id).mid(5);
                FeedItem item;
                item.kind = QStringLiteral("song");
                item.videoId = id;
                item.title = QString::fromStdString(r.title);
                item.subtitle = QString::fromStdString(r.artist);
                item.thumb = thumbFor_.value(QString::fromStdString(r.id), YtFeed::videoThumb(id));
                if (item.title.isEmpty()) continue;
                items << item.toVariant();
                if (items.size() >= static_cast<int>(plan.maxItems)) break;
            }
        }
        done(shelf(items));
        return;
    }

    struct Shared {
        QVector<QList<FeedItem>> results;
        int remaining = 0;
    };
    auto shared = std::make_shared<Shared>();
    const int count = static_cast<int>(plan.queries.size());
    shared->results.resize(count);
    shared->remaining = count;
    if (count == 0) {
        done(shelf({}));
        return;
    }
    const lyric::core::SectionPlan copy = plan;
    for (int i = 0; i < count; ++i) {
        searchOnline(QString::fromStdString(plan.queries[static_cast<std::size_t>(i)]), 20, [this, shared, i, copy, shelf, done](QList<FeedItem> items) {
            shared->results[i] = items;
            if (--shared->remaining > 0) return;
            if (copy.kind == "mixes") {
                // One card per query (an artist): a mix made from that artist's songs.
                QVariantList cards;
                for (int q = 0; q < shared->results.size(); ++q) {
                    QString thumb;
                    for (const FeedItem& item : std::as_const(shared->results[q])) {
                        if (item.kind == QLatin1String("song") && !item.thumb.isEmpty()) { thumb = item.thumb; break; }
                    }
                    if (shared->results[q].isEmpty()) continue;
                    const QString artist = QString::fromStdString(copy.queries[static_cast<std::size_t>(q)]);
                    FeedItem card;
                    card.kind = QStringLiteral("mix");
                    card.title = tr("%1 Mix").arg(artist);
                    card.subtitle = tr("Songs you love and more like them");
                    card.thumb = thumb;
                    QVariantMap m = card.toVariant();
                    m[QStringLiteral("mixQuery")] = artist;
                    m[QStringLiteral("playable")] = true;
                    cards << m;
                }
                done(shelf(cards));
                return;
            }
            QList<FeedItem> merged;
            for (const QList<FeedItem>& part : std::as_const(shared->results)) merged += part;
            done(shelf(pickForShelf(merged, copy)));
        });
    }
}

void YouTubeController::buildDiscover() {
    if (!player_) return;
    const quint64 serial = ++discoverSerial_;
    if (seenIds_.isEmpty() && seenQueries_.isEmpty()) loadDiscoverMemory();

    lyric::core::PlannerInput input;
    input.taste = player_->taste();
    input.seed = QRandomGenerator::global()->generate64();
    const QDate today = QDate::currentDate();
    input.year = today.year();
    input.month = today.month();
    for (const QString& q : std::as_const(seenQueries_)) input.avoid.insert(q.toStdString());
    const std::vector<lyric::core::SectionPlan> plans = lyric::core::planDiscover(input);

    struct Shared {
        QVector<QVariantMap> shelves;
        int remaining = 0;
    };
    auto shared = std::make_shared<Shared>();
    shared->shelves.resize(static_cast<int>(plans.size()));
    shared->remaining = static_cast<int>(plans.size());
    discoverPending_ = shared->remaining;
    emit loadingChanged();

    for (const lyric::core::SectionPlan& plan : plans) {
        // Remember what is asked for, so the next refresh asks for other things.
        for (const std::string& q : plan.queries) seenQueries_ << QString::fromStdString(q);
        if (!plan.tag.empty()) seenQueries_ << QString::fromStdString(plan.tag);
    }

    for (int i = 0; i < static_cast<int>(plans.size()); ++i) {
        runPlan(plans[static_cast<std::size_t>(i)], [this, shared, i, serial](QVariantMap shelf) {
            if (serial != discoverSerial_) return;  // a newer refresh replaced this one
            shared->shelves[i] = shelf;
            --discoverPending_;
            --shared->remaining;
            // Shelves appear as they arrive, in the planned order.
            discoverShelves_.clear();
            for (const QVariantMap& s : std::as_const(shared->shelves)) {
                if (!s.value(QStringLiteral("items")).toList().isEmpty()) discoverShelves_ << s;
            }
            rebuildFeed();
            if (shared->remaining == 0) {
                for (const QVariant& shelfV : std::as_const(discoverShelves_)) {
                    for (const QVariant& itemV : shelfV.toMap().value(QStringLiteral("items")).toList()) {
                        const QVariantMap item = itemV.toMap();
                        const QString id = item.value(QStringLiteral("videoId")).toString();
                        if (!id.isEmpty()) seenIds_ << QStringLiteral("v:") + id;
                        else if (!item.value(QStringLiteral("browseId")).toString().isEmpty()) seenIds_ << QStringLiteral("b:") + item.value(QStringLiteral("browseId")).toString();
                    }
                }
                saveDiscoverMemory();
                prewarmFeed();
            }
            emit loadingChanged();
        });
    }
}

void YouTubeController::playMix(const QVariantMap& item) {
    const QString query = item.value(QStringLiteral("mixQuery")).toString();
    if (query.isEmpty()) return;
    emit message(tr("Making your mix..."));
    searchOnline(query, 30, [this, query](QList<FeedItem> items) {
        QVariantList songs;
        for (const FeedItem& i : items) {
            if (i.playable() && (i.kind == QLatin1String("song") || i.kind == QLatin1String("video"))) songs << i.toVariant();
        }
        if (songs.isEmpty()) {
            emit message(tr("Could not make this mix right now."));
            return;
        }
        // The best match first, the rest in a fresh order each time, so a mix is not the same every time.
        std::mt19937_64 rng(QRandomGenerator::global()->generate64());
        if (songs.size() > 2) std::shuffle(songs.begin() + 1, songs.end(), rng);
        playList(songs, 0);
    });
}

} // namespace lyric::ui
