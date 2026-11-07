#pragma once

#include <QByteArray>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QVariantMap>

#include <optional>

namespace lyric::ui {

/// One card on the Discover page.
struct FeedItem {
    QString kind;        ///< "song", "video", "album", "playlist", "artist"
    QString videoId;     ///< playable when not empty
    QString playlistId;
    QString browseId;
    QString title;
    QString subtitle;    ///< artist / channel / "Album - Artist"
    QString thumb;       ///< picture address (https)
    QString duration;    ///< "3:21" or ""
    QString meta;        ///< video cards: "156K views - 6 days ago" (or "")
    QString avatar;      ///< video cards: the channel's round picture (or "")
    bool explicitContent = false;  ///< carries YouTube Music's "E" badge
    bool playable() const { return !videoId.isEmpty(); }
    QVariantMap toVariant() const;
};

/// A titled row of cards ("Quick picks", "Trending music").
struct FeedSection {
    QString title;
    QString source;      ///< "music" or "youtube"
    QList<FeedItem> items;
    QVariantMap toVariant() const;
};

struct FeedPage {
    QList<FeedSection> sections;
    QString continuation;  ///< token for the next page, "" when there is none
};

/// Reading YouTube's internal feed answers ("InnerTube" JSON) into cards. The answers are deeply
/// nested and change shape from time to time, so nothing here relies on exact positions: it looks
/// for the pieces it knows (titles, picture lists, video / playlist / browse ids) wherever they are
/// inside each shelf, and gives up on a card, never on the page, when one is missing.
class YtFeed {
public:
    static constexpr const char* kMusicClientName = "WEB_REMIX";
    static constexpr const char* kMusicClientVersion = "1.20250310.01.00";
    static constexpr const char* kWebClientName = "WEB";
    static constexpr const char* kWebClientVersion = "2.20250310.00.00";

    /// The request bodies (JSON) for the browse endpoint.
    static QByteArray musicHomeRequest(const QString& language, const QString& country);
    static QByteArray youtubeHomeRequest(const QString& language, const QString& country);
    /// The body of a YouTube Music search (the "search" endpoint).
    /// `params` is YouTube Music's search filter (e.g. songs only); empty searches everything.
    static QByteArray musicSearchRequest(const QString& query, const QString& language, const QString& country,
                                         const QString& params = QString());
    /// A search of youtube.com itself, for videos (`params` is its "type: video" filter by default).
    static QByteArray webSearchRequest(const QString& query, const QString& language, const QString& country,
                                       const QString& params = QStringLiteral("EgIQAQ=="));
    /// The search filter that makes YouTube Music answer with songs only.
    static QString musicSongsFilter() { return QStringLiteral("EgWKAQIIAWoMEA4QChADEAQQCRAF"); }
    static QByteArray continuationRequest(const QString& clientName, const QString& clientVersion, const QString& language,
                                          const QString& country);

    static FeedPage parseMusicHome(const QJsonObject& response);
    static FeedPage parseMusicSearch(const QJsonObject& response);
    /// Videos of a youtube.com search answer, in order, one section.
    static FeedPage parseWebSearch(const QJsonObject& response);
    static FeedPage parseMusicContinuation(const QJsonObject& response);
    static FeedPage parseYoutubeHome(const QJsonObject& response);

    /// A yt-dlp "flat" listing (search results, a playlist, a channel) as cards.
    static QList<FeedItem> parseFlatList(const QJsonObject& ytdlpJson, const QString& kind);

    /// The standard picture of a video (always a JPEG); "" if there is no id.
    static QString videoThumb(const QString& videoId);
    /// "3:21" for 201 seconds, "1:02:03" for an hour and more, "" for 0 or less.
    static QString durationText(double seconds);
    /// "Song - Artist - 3.2M plays" -> kind hint "song" and the rest.
    static QString stripKindPrefix(QString subtitle, QString* kindHint);

    /// Builds a card from one renderer object (public for tests).
    static std::optional<FeedItem> itemFromRenderer(const QString& rendererName, const QJsonObject& renderer);
};

} // namespace lyric::ui
