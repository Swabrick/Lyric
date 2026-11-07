#include "YtFeed.hpp"

#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSet>

namespace lyric::ui {

namespace {

/// The first value stored under `key` anywhere inside `v` (depth first).
QJsonValue findFirst(const QJsonValue& v, const QString& key, int depth = 0) {
    if (depth > 24) return QJsonValue(QJsonValue::Undefined);
    if (v.isObject()) {
        const QJsonObject o = v.toObject();
        const auto direct = o.constFind(key);
        if (direct != o.constEnd()) return direct.value();
        for (auto it = o.constBegin(); it != o.constEnd(); ++it) {
            const QJsonValue found = findFirst(it.value(), key, depth + 1);
            if (!found.isUndefined()) return found;
        }
    } else if (v.isArray()) {
        for (const QJsonValue& child : v.toArray()) {
            const QJsonValue found = findFirst(child, key, depth + 1);
            if (!found.isUndefined()) return found;
        }
    }
    return QJsonValue(QJsonValue::Undefined);
}

/// Every object stored under `key` anywhere inside `v`.
void findAll(const QJsonValue& v, const QString& key, QList<QJsonObject>& out, int depth = 0) {
    if (depth > 24) return;
    if (v.isObject()) {
        const QJsonObject o = v.toObject();
        for (auto it = o.constBegin(); it != o.constEnd(); ++it) {
            if (it.key() == key && it.value().isObject()) {
                out.append(it.value().toObject());
            } else {
                findAll(it.value(), key, out, depth + 1);
            }
        }
    } else if (v.isArray()) {
        for (const QJsonValue& child : v.toArray()) findAll(child, key, out, depth + 1);
    }
}

/// Text of a "runs" / "simpleText" object ({"runs":[{"text":"a"},{"text":" - "}]}).
QString textOf(const QJsonValue& v) {
    if (v.isString()) return v.toString();
    const QJsonObject o = v.toObject();
    if (o.contains(QLatin1String("simpleText"))) return o.value(QLatin1String("simpleText")).toString();
    QString out;
    for (const QJsonValue& run : o.value(QLatin1String("runs")).toArray()) out += run.toObject().value(QLatin1String("text")).toString();
    return out;
}

/// The biggest picture in the first "thumbnails" list found.
QString bestThumb(const QJsonValue& v) {
    const QJsonValue list = findFirst(v, QStringLiteral("thumbnails"));
    QString best;
    int bestWidth = -1;
    for (const QJsonValue& t : list.toArray()) {
        const QJsonObject o = t.toObject();
        const int w = o.value(QLatin1String("width")).toInt(0);
        if (w >= bestWidth && !o.value(QLatin1String("url")).toString().isEmpty()) {
            bestWidth = w;
            best = o.value(QLatin1String("url")).toString();
        }
    }
    if (best.startsWith(QLatin1String("//"))) best.prepend(QStringLiteral("https:"));
    // Square album art from Google's image servers can be asked for in a bigger size.
    static const QRegularExpression size(QStringLiteral("=w\\d+-h\\d+(-[^/]*)?$"));
    if (best.contains(QLatin1String("googleusercontent.com")) && best.contains(size)) {
        best.replace(size, QStringLiteral("=w544-h544-l90-rj"));
    }
    return best;
}

QString idString(const QJsonValue& v, const QString& key) {
    const QJsonValue found = findFirst(v, key);
    return found.isString() ? found.toString() : QString();
}

QString fixed(const QString& s) {
    return s.trimmed();
}

} // namespace

QVariantMap FeedItem::toVariant() const {
    QVariantMap m;
    m[QStringLiteral("kind")] = kind;
    m[QStringLiteral("videoId")] = videoId;
    m[QStringLiteral("playlistId")] = playlistId;
    m[QStringLiteral("browseId")] = browseId;
    m[QStringLiteral("title")] = title;
    m[QStringLiteral("subtitle")] = subtitle;
    m[QStringLiteral("thumb")] = thumb;
    m[QStringLiteral("duration")] = duration;
    m[QStringLiteral("meta")] = meta;
    m[QStringLiteral("avatar")] = avatar;
    m[QStringLiteral("explicit")] = explicitContent;
    m[QStringLiteral("playable")] = playable();
    return m;
}

QVariantMap FeedSection::toVariant() const {
    QVariantMap m;
    m[QStringLiteral("title")] = title;
    m[QStringLiteral("source")] = source;
    QVariantList list;
    for (const FeedItem& item : items) list << item.toVariant();
    m[QStringLiteral("items")] = list;
    return m;
}

QString YtFeed::videoThumb(const QString& videoId) {
    return videoId.isEmpty() ? QString() : QStringLiteral("https://i.ytimg.com/vi/%1/hq720.jpg").arg(videoId);
}

QString YtFeed::durationText(double seconds) {
    if (seconds <= 0) return {};
    const long long total = static_cast<long long>(seconds + 0.5);
    const long long h = total / 3600, m = (total % 3600) / 60, s = total % 60;
    if (h > 0) return QStringLiteral("%1:%2:%3").arg(h).arg(m, 2, 10, QLatin1Char('0')).arg(s, 2, 10, QLatin1Char('0'));
    return QStringLiteral("%1:%2").arg(m).arg(s, 2, 10, QLatin1Char('0'));
}

QString YtFeed::stripKindPrefix(QString subtitle, QString* kindHint) {
    static const QRegularExpression prefix(QStringLiteral("^(Song|Video|Album|Single|EP|Playlist|Artist|Podcast|Episode)\\s*[\\x{2022}\\-\\x{00B7}]\\s*"),
                                           QRegularExpression::CaseInsensitiveOption);
    const auto m = prefix.match(subtitle);
    if (m.hasMatch()) {
        if (kindHint) *kindHint = m.captured(1).toLower();
        subtitle.remove(0, m.capturedLength());
    }
    return subtitle.trimmed();
}

QByteArray YtFeed::musicHomeRequest(const QString& language, const QString& country) {
    QJsonObject client{{"clientName", QString::fromLatin1(kMusicClientName)},
                       {"clientVersion", QString::fromLatin1(kMusicClientVersion)},
                       {"hl", language},
                       {"gl", country}};
    QJsonObject body{{"context", QJsonObject{{"client", client}}}, {"browseId", QStringLiteral("FEmusic_home")}};
    return QJsonDocument(body).toJson(QJsonDocument::Compact);
}

QByteArray YtFeed::musicSearchRequest(const QString& query, const QString& language, const QString& country,
                                      const QString& params) {
    QJsonObject client{{"clientName", QString::fromLatin1(kMusicClientName)},
                       {"clientVersion", QString::fromLatin1(kMusicClientVersion)},
                       {"hl", language},
                       {"gl", country}};
    QJsonObject body{{"context", QJsonObject{{"client", client}}}, {"query", query}};
    if (!params.isEmpty()) body.insert(QStringLiteral("params"), params);
    return QJsonDocument(body).toJson(QJsonDocument::Compact);
}

QByteArray YtFeed::webSearchRequest(const QString& query, const QString& language, const QString& country,
                                    const QString& params) {
    QJsonObject client{{"clientName", QString::fromLatin1(kWebClientName)},
                       {"clientVersion", QString::fromLatin1(kWebClientVersion)},
                       {"hl", language},
                       {"gl", country}};
    QJsonObject body{{"context", QJsonObject{{"client", client}}}, {"query", query}};
    if (!params.isEmpty()) body.insert(QStringLiteral("params"), params);
    return QJsonDocument(body).toJson(QJsonDocument::Compact);
}

QByteArray YtFeed::youtubeHomeRequest(const QString& language, const QString& country) {
    QJsonObject client{{"clientName", QString::fromLatin1(kWebClientName)},
                       {"clientVersion", QString::fromLatin1(kWebClientVersion)},
                       {"hl", language},
                       {"gl", country}};
    QJsonObject body{{"context", QJsonObject{{"client", client}}}, {"browseId", QStringLiteral("FEwhat_to_watch")}};
    return QJsonDocument(body).toJson(QJsonDocument::Compact);
}

QByteArray YtFeed::continuationRequest(const QString& clientName, const QString& clientVersion, const QString& language,
                                       const QString& country) {
    QJsonObject client{{"clientName", clientName}, {"clientVersion", clientVersion}, {"hl", language}, {"gl", country}};
    return QJsonDocument(QJsonObject{{"context", QJsonObject{{"client", client}}}}).toJson(QJsonDocument::Compact);
}

std::optional<FeedItem> YtFeed::itemFromRenderer(const QString& name, const QJsonObject& r) {
    FeedItem item;
    QString subtitle;
    if (name == QLatin1String("musicResponsiveListItemRenderer")) {
        const QJsonArray columns = r.value(QLatin1String("flexColumns")).toArray();
        auto column = [&](int i) {
            if (i >= columns.size()) return QString();
            return textOf(columns[i].toObject().value(QLatin1String("musicResponsiveListItemFlexColumnRenderer")).toObject().value(QLatin1String("text")));
        };
        item.title = fixed(column(0));
        subtitle = fixed(column(1));
        const QJsonArray fixedColumns = r.value(QLatin1String("fixedColumns")).toArray();
        if (!fixedColumns.isEmpty()) {
            item.duration = fixed(textOf(fixedColumns[0].toObject().value(QLatin1String("musicResponsiveListItemFixedColumnRenderer")).toObject().value(QLatin1String("text"))));
        }
    } else if (name == QLatin1String("musicTwoRowItemRenderer")) {
        item.title = fixed(textOf(r.value(QLatin1String("title"))));
        subtitle = fixed(textOf(r.value(QLatin1String("subtitle"))));
    } else if (name == QLatin1String("videoRenderer") || name == QLatin1String("gridVideoRenderer") || name == QLatin1String("compactVideoRenderer")) {
        item.title = fixed(textOf(r.value(QLatin1String("title"))));
        subtitle = fixed(textOf(r.contains(QLatin1String("longBylineText")) ? r.value(QLatin1String("longBylineText")) : r.value(QLatin1String("ownerText"))));
        item.duration = fixed(textOf(r.value(QLatin1String("lengthText"))));
        if (item.duration.isEmpty()) item.duration = fixed(textOf(findFirst(r, QStringLiteral("thumbnailOverlayTimeStatusRenderer")).toObject().value(QLatin1String("text"))));
        // "156K views" and "6 days ago", and the channel's round picture, for the video cards.
        const QString views = fixed(textOf(r.contains(QLatin1String("shortViewCountText")) ? r.value(QLatin1String("shortViewCountText")) : r.value(QLatin1String("viewCountText"))));
        const QString age = fixed(textOf(r.value(QLatin1String("publishedTimeText"))));
        item.meta = (!views.isEmpty() && !age.isEmpty()) ? views + QStringLiteral(" \u2022 ") + age : views + age;
        const QJsonValue owner = r.contains(QLatin1String("channelThumbnailSupportedRenderers")) ? r.value(QLatin1String("channelThumbnailSupportedRenderers")) : r.value(QLatin1String("channelThumbnail"));
        QString avatar = bestThumb(owner);
        if (avatar.startsWith(QLatin1String("http"))) item.avatar = avatar;
    } else {
        return std::nullopt;
    }
    if (item.title.isEmpty()) return std::nullopt;

    // YouTube Music marks explicit songs with a badge whose icon is MUSIC_EXPLICIT_BADGE.
    item.explicitContent = name.startsWith(QLatin1String("music")) &&
                           QJsonDocument(r).toJson(QJsonDocument::Compact).contains("MUSIC_EXPLICIT_BADGE");
    item.videoId = r.value(QLatin1String("videoId")).toString();
    if (item.videoId.isEmpty()) item.videoId = idString(r, QStringLiteral("videoId"));
    item.playlistId = idString(r, QStringLiteral("playlistId"));
    item.browseId = idString(r, QStringLiteral("browseId"));
    item.thumb = bestThumb(r);

    QString hint;
    item.subtitle = stripKindPrefix(subtitle, &hint);
    const bool music = name.startsWith(QLatin1String("music"));
    if (!item.videoId.isEmpty()) {
        item.kind = (music && hint != QLatin1String("video")) ? QStringLiteral("song") : QStringLiteral("video");
    } else if (item.browseId.startsWith(QLatin1String("MPRE")) || hint == QLatin1String("album") || hint == QLatin1String("single") || hint == QLatin1String("ep")) {
        item.kind = QStringLiteral("album");
    } else if (item.browseId.startsWith(QLatin1String("UC")) || hint == QLatin1String("artist")) {
        item.kind = QStringLiteral("artist");
    } else if (!item.playlistId.isEmpty() || item.browseId.startsWith(QLatin1String("VL")) || hint == QLatin1String("playlist")) {
        item.kind = QStringLiteral("playlist");
    } else {
        return std::nullopt;  // nothing to play or open
    }
    // A plain video's picture is the video's own JPEG (the feed's address may carry signing options
    // or be a format Qt cannot read); music art from Google's servers is kept as given.
    if (item.kind == QLatin1String("video") && !item.videoId.isEmpty() && !item.thumb.contains(QLatin1String("googleusercontent"))) {
        item.thumb = videoThumb(item.videoId);
    } else if (item.thumb.isEmpty() && !item.videoId.isEmpty()) {
        item.thumb = videoThumb(item.videoId);
    }
    return item;
}

namespace {

/// Cards of one shelf object: every renderer of a known kind inside its "contents".
QList<FeedItem> itemsOfShelf(const QJsonObject& shelf) {
    QList<FeedItem> items;
    const QJsonArray contents = shelf.value(QLatin1String("contents")).toArray();
    for (const QJsonValue& entry : contents) {
        const QJsonObject o = entry.toObject();
        for (auto it = o.constBegin(); it != o.constEnd(); ++it) {
            if (!it.value().isObject()) continue;
            if (const auto item = YtFeed::itemFromRenderer(it.key(), it.value().toObject())) {
                items.append(*item);
            }
        }
    }
    return items;
}

QString shelfTitle(const QJsonObject& shelf) {
    const QJsonObject header = shelf.value(QLatin1String("header")).toObject();
    QString title = textOf(findFirst(header, QStringLiteral("title")));
    if (title.isEmpty()) title = textOf(shelf.value(QLatin1String("title")));
    return title.trimmed();
}

QString continuationOf(const QJsonObject& response) {
    const QJsonValue next = findFirst(response, QStringLiteral("nextContinuationData"));
    return next.toObject().value(QLatin1String("continuation")).toString();
}

FeedPage parseMusicSections(const QJsonValue& root) {
    FeedPage page;
    QList<QJsonObject> lists;
    findAll(root, QStringLiteral("sectionListRenderer"), lists);
    QList<QJsonObject> continuations;
    findAll(root, QStringLiteral("sectionListContinuation"), continuations);
    lists += continuations;
    for (const QJsonObject& list : lists) {
        for (const QJsonValue& entry : list.value(QLatin1String("contents")).toArray()) {
            const QJsonObject section = entry.toObject();
            for (const char* name : {"musicCarouselShelfRenderer", "musicShelfRenderer", "musicImmersiveCarouselShelfRenderer", "musicPlaylistShelfRenderer"}) {
                const QJsonValue shelf = section.value(QLatin1String(name));
                if (!shelf.isObject()) continue;
                FeedSection out;
                out.source = QStringLiteral("music");
                out.title = shelfTitle(shelf.toObject());
                out.items = itemsOfShelf(shelf.toObject());
                if (!out.items.isEmpty()) {
                    if (out.title.isEmpty()) out.title = QObject::tr("More music");
                    page.sections.append(out);
                }
            }
        }
        if (page.continuation.isEmpty()) page.continuation = continuationOf(list);
    }
    return page;
}

} // namespace

FeedPage YtFeed::parseMusicHome(const QJsonObject& response) {
    FeedPage page = parseMusicSections(response);
    if (page.continuation.isEmpty()) page.continuation = continuationOf(response);
    return page;
}

FeedPage YtFeed::parseMusicSearch(const QJsonObject& response) {
    // Search answers use sectionListRenderer / musicShelfRenderer structures, not the
    // browse-home response shape. Reuse the robust renderer parser over the search tree.
    FeedPage page;
    QList<QJsonObject> renderers;
    const QStringList names = {QStringLiteral("musicResponsiveListItemRenderer"),
                               QStringLiteral("musicTwoRowItemRenderer"),
                               QStringLiteral("videoRenderer"),
                               QStringLiteral("compactVideoRenderer")};
    for (const QString& name : names) {
        QList<QJsonObject> found;
        findAll(response, name, found);
        renderers.append(found);
    }
    QSet<QString> seen;
    FeedSection section;
    section.source = QStringLiteral("music");
    section.title = QObject::tr("Search results");
    for (int i = 0; i < renderers.size(); ++i) {
        // The renderer name is inferred from its identifying fields below. Search results
        // are mostly musicResponsiveListItemRenderer; video cards are accepted as fallback.
        const QJsonObject& renderer = renderers[i];
        QString name = renderer.contains(QLatin1String("flexColumns"))
                           ? QStringLiteral("musicResponsiveListItemRenderer")
                           : ((renderer.contains(QLatin1String("longBylineText")) || renderer.contains(QLatin1String("ownerText")))
                                  ? (renderer.contains(QLatin1String("ownerText")) ? QStringLiteral("compactVideoRenderer") : QStringLiteral("videoRenderer")) : QStringLiteral("musicTwoRowItemRenderer"));
        const auto item = itemFromRenderer(name, renderer);
        if (!item || item->title.isEmpty()) continue;
        const QString key = !item->videoId.isEmpty() ? item->videoId : item->title + QLatin1Char('|') + item->subtitle;
        if (seen.contains(key)) continue;
        seen.insert(key);
        section.items.append(*item);
    }
    if (!section.items.isEmpty()) page.sections.append(section);
    return page;
}

FeedPage YtFeed::parseWebSearch(const QJsonObject& response) {
    FeedPage page;
    QList<QJsonObject> renderers;
    findAll(response, QStringLiteral("videoRenderer"), renderers);
    FeedSection section;
    section.source = QStringLiteral("youtube");
    section.title = QObject::tr("Search results");
    QSet<QString> seen;
    for (const QJsonObject& renderer : renderers) {
        const auto item = itemFromRenderer(QStringLiteral("videoRenderer"), renderer);
        if (!item || item->videoId.isEmpty() || seen.contains(item->videoId)) continue;
        seen.insert(item->videoId);
        section.items.append(*item);
    }
    if (!section.items.isEmpty()) page.sections.append(section);
    return page;
}

FeedPage YtFeed::parseMusicContinuation(const QJsonObject& response) {
    FeedPage page = parseMusicSections(response.value(QLatin1String("continuationContents")));
    if (page.continuation.isEmpty()) page.continuation = continuationOf(response);
    return page;
}

FeedPage YtFeed::parseYoutubeHome(const QJsonObject& response) {
    FeedPage page;
    QList<QJsonObject> grids;
    findAll(response, QStringLiteral("richGridRenderer"), grids);
    QList<FeedItem> loose;
    for (const QJsonObject& grid : grids) {
        for (const QJsonValue& entry : grid.value(QLatin1String("contents")).toArray()) {
            const QJsonObject o = entry.toObject();
            if (o.contains(QLatin1String("richItemRenderer"))) {
                const QJsonObject content = o.value(QLatin1String("richItemRenderer")).toObject().value(QLatin1String("content")).toObject();
                for (auto it = content.constBegin(); it != content.constEnd(); ++it) {
                    if (const auto item = itemFromRenderer(it.key(), it.value().toObject())) loose.append(*item);
                }
            } else if (o.contains(QLatin1String("richSectionRenderer"))) {
                const QJsonObject shelf = findFirst(o, QStringLiteral("richShelfRenderer")).toObject();
                FeedSection section;
                section.source = QStringLiteral("youtube");
                section.title = textOf(shelf.value(QLatin1String("title")));
                for (const QJsonValue& inner : shelf.value(QLatin1String("contents")).toArray()) {
                    const QJsonObject content = inner.toObject().value(QLatin1String("richItemRenderer")).toObject().value(QLatin1String("content")).toObject();
                    for (auto it = content.constBegin(); it != content.constEnd(); ++it) {
                        if (const auto item = itemFromRenderer(it.key(), it.value().toObject())) section.items.append(*item);
                    }
                }
                if (!section.items.isEmpty()) {
                    if (section.title.isEmpty()) section.title = QObject::tr("From the web");
                    page.sections.append(section);
                }
            }
        }
    }
    // The plain grid becomes rows of ten.
    static const char* const titles[] = {"Popular on YouTube", "More to watch", "Keep exploring"};
    int row = 0;
    for (int i = 0; i < loose.size(); i += 10, ++row) {
        FeedSection section;
        section.source = QStringLiteral("youtube");
        section.title = QObject::tr(titles[std::min(row, 2)]);
        section.items = loose.mid(i, 10);
        page.sections.append(section);
    }
    return page;
}

QList<FeedItem> YtFeed::parseFlatList(const QJsonObject& json, const QString& kind) {
    QList<FeedItem> items;
    for (const QJsonValue& v : json.value(QLatin1String("entries")).toArray()) {
        const QJsonObject e = v.toObject();
        const QString id = e.value(QLatin1String("id")).toString();
        const QString title = e.value(QLatin1String("title")).toString().trimmed();
        if (id.isEmpty() || title.isEmpty()) continue;
        FeedItem item;
        item.title = title;
        const QString url = e.value(QLatin1String("url")).toString();
        const bool isPlaylist = url.contains(QLatin1String("/playlist?")) || id.startsWith(QLatin1String("PL")) || id.startsWith(QLatin1String("OLAK"));
        const bool isChannel = id.startsWith(QLatin1String("UC")) && id.size() > 20;
        if (isPlaylist) {
            item.kind = QStringLiteral("playlist");
            item.playlistId = id;
        } else if (isChannel) {
            item.kind = QStringLiteral("artist");
            item.browseId = id;
        } else {
            item.kind = kind;
            item.videoId = id;
        }
        QString who = e.value(QLatin1String("channel")).toString();
        if (who.isEmpty()) who = e.value(QLatin1String("uploader")).toString();
        // "Artist - Topic" channels are YouTube's auto-generated music channels: those are songs.
        if (who.endsWith(QLatin1String(" - Topic")) && item.kind == QLatin1String("video")) item.kind = QStringLiteral("song");
        who.remove(QRegularExpression(QStringLiteral(" - Topic$")));
        item.subtitle = who;
        item.duration = durationText(e.value(QLatin1String("duration")).toDouble());
        // A video's own JPEG: the listed pictures are often WebP or carry signing options. Other things
        // (playlists, channels) keep the biggest picture listed.
        if (!item.videoId.isEmpty()) {
            item.thumb = videoThumb(item.videoId);
        } else {
            int bestWidth = -1;
            for (const QJsonValue& t : e.value(QLatin1String("thumbnails")).toArray()) {
                const QJsonObject o = t.toObject();
                const int w = o.value(QLatin1String("width")).toInt(0);
                const QString u = o.value(QLatin1String("url")).toString();
                if (w >= bestWidth && !u.isEmpty() && !u.endsWith(QLatin1String(".webp"))) {
                    bestWidth = w;
                    item.thumb = u;
                }
            }
        }
        items.append(item);
    }
    return items;
}

} // namespace lyric::ui
