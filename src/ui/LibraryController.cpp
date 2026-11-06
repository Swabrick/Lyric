#include "LibraryController.hpp"

#include "CoverImageProvider.hpp"
#include "QueueModel.hpp"

#include "Lyric/core/LibraryScanner.hpp"
#include "Lyric/core/LocalBrowse.hpp"
#include "Lyric/core/MoodClassifier.hpp"
#include "Lyric/core/SimilarityRanker.hpp"

#include <QDate>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QMetaObject>
#include <QRandomGenerator>

#include <algorithm>
#include <unordered_map>
#include <chrono>

namespace lyric::ui {

using lyric::core::LibraryTrack;

namespace {

QString fromDb(const std::string& s) {
    return QString::fromUtf8(s.c_str(), static_cast<qsizetype>(s.size()));
}

std::string toDb(const QString& s) {
    const QByteArray b = s.toUtf8();
    return std::string(b.constData(), static_cast<std::size_t>(b.size()));
}

QString songsText(int n) {
    return n == 1 ? QStringLiteral("1 song") : QStringLiteral("%1 songs").arg(n);
}

constexpr int kSongsLimit = 20000;

const QStringList kTrackRoles{"path", "title", "artist", "album", "duration", "durationText", "cover", "plays", "liked", "number", "unplayable", "explicit"};

} // namespace

LibraryController::LibraryController(PlayerController* player, const QString& databasePath, QObject* parent)
    : QObject(parent),
      player_(player),
      db_(std::make_unique<lyric::core::LibraryDatabase>(toDb(databasePath))),
      recentlyAdded_(new RecordListModel(kTrackRoles, this)),
      recentlyPlayed_(new RecordListModel(kTrackRoles, this)),
      mostPlayed_(new RecordListModel(kTrackRoles, this)),
      mixes_(new RecordListModel({"kind", "title", "subtitle", "cover"}, this)),
      albums_(new RecordListModel({"album", "artist", "year", "trackCount", "cover", "subtitle"}, this)),
      artists_(new RecordListModel({"name", "trackCount", "albumCount", "cover", "subtitle"}, this)),
      songs_(new RecordListModel(kTrackRoles, this)),
      playlists_(new RecordListModel({"id", "title", "subtitle", "cover", "icon"}, this)),
      playlistGrid_(new RecordListModel({"id", "title", "subtitle", "cover", "icon"}, this)),
      suggestions_(new RecordListModel(kTrackRoles, this)),
      searchSongs_(new RecordListModel(kTrackRoles, this)),
      searchArtists_(new RecordListModel({"name", "trackCount", "albumCount", "cover", "subtitle"}, this)),
      searchAlbums_(new RecordListModel({"album", "artist", "year", "trackCount", "cover", "subtitle"}, this)),
      recentSearches_(new RecordListModel({"text"}, this)),
      detailTracks_(new RecordListModel(kTrackRoles, this)) {
    refreshSoon_.setSingleShot(true);
    refreshSoon_.setInterval(60);
    connect(&refreshSoon_, &QTimer::timeout, this, &LibraryController::refresh);

    if (player_) {
        connect(player_, &PlayerController::trackStarted, this, [this](const QString& path) {
            db_->recordPlay(toDb(path));
            refreshSoon_.start();
        });
        connect(player_, &PlayerController::trackChanged, this, &LibraryController::likesChanged);
        // Autoplay (and the whole-library shuffle) draws from every song in the library.
        player_->setLibraryProvider([this]() {
            QStringList all;
            for (const LibraryTrack& t : db_->allTracks()) {
                all << fromDb(t.path);
            }
            return all;
        });
        // ...but when a list ends, Autoplay picks songs that go with the last one (same artist or genre, similar tempo).
        player_->setSimilarProvider([this](const QString& seed) { return similarPaths(seed, 60); });
    }

    refresh();
    if (!db_->folders().empty()) {
        startScan();  // pick up changes made while the app was closed (quick when nothing changed)
    }
}

LibraryController::~LibraryController() {
    cancelRequested_ = true;
    if (scanThread_.joinable()) {
        scanThread_.join();
    }
}

bool LibraryController::hasMusic() const {
    return db_->trackCount() > 0;
}

int LibraryController::trackCount() const {
    return db_->trackCount();
}

QStringList LibraryController::folders() const {
    QStringList out;
    for (const std::string& f : db_->folders()) {
        out << fromDb(f);
    }
    return out;
}

int LibraryController::likedCount() const {
    return db_->likedCount();
}

bool LibraryController::currentLiked() const {
    if (!player_ || player_->currentPath().isEmpty()) {
        return false;
    }
    const auto track = db_->track(toDb(player_->currentPath()));
    return track && track->liked;
}

// ---------------------------------------------------------------- rows

QString LibraryController::coverUrl(const std::string& path) {
    return path.empty() ? QString() : CoverImageProvider::urlForPath(fromDb(path));
}

QVariantMap LibraryController::trackRow(const LibraryTrack& t, int number) const {
    QVariantMap row;
    row["path"] = fromDb(t.path);
    row["title"] = fromDb(t.title);
    row["artist"] = fromDb(t.artist);
    row["album"] = fromDb(t.album);
    row["duration"] = t.durationSeconds;
    row["durationText"] = QueueModel::formatDuration(t.durationSeconds);
    row["cover"] = coverUrl(t.path);
    row["plays"] = t.playCount;
    row["liked"] = t.liked;
    row["number"] = number;
    // A song whose file has gone (moved, deleted, a drive that is not plugged in) cannot be played.
    row["unplayable"] = !QFileInfo::exists(fromDb(t.path));
    row["explicit"] = false;  // local files: explicit tags are read in a later step
    return row;
}

QVector<QVariantMap> LibraryController::trackRows(const std::vector<LibraryTrack>& tracks) const {
    QVector<QVariantMap> rows;
    rows.reserve(static_cast<qsizetype>(tracks.size()));
    int n = 0;
    for (const LibraryTrack& t : tracks) {
        QVariantMap row = trackRow(t, n + 1);
        if (!showUnplayable_ && row.value(QStringLiteral("unplayable")).toBool()) {
            continue;  // hidden unless "Show unplayable songs" is on
        }
        row["number"] = ++n;
        rows.push_back(std::move(row));
    }
    return rows;
}

void LibraryController::setShowUnplayable(bool show) {
    if (show == showUnplayable_) {
        return;
    }
    showUnplayable_ = show;
    refresh();
    reloadDetail();
}

namespace {

QVariantMap albumRow(const lyric::core::LibraryAlbum& a, const QString& cover) {
    QVariantMap row;
    row["album"] = fromDb(a.album);
    row["artist"] = fromDb(a.artist);
    row["year"] = a.year;
    row["trackCount"] = a.trackCount;
    row["cover"] = cover;
    QString sub = fromDb(a.artist);
    if (a.year > 0) {
        sub += (sub.isEmpty() ? QString() : QStringLiteral(" \u2022 ")) + QString::number(a.year);
    }
    row["subtitle"] = sub;
    return row;
}

QVariantMap artistRow(const lyric::core::LibraryArtist& a, const QString& cover) {
    QVariantMap row;
    row["name"] = fromDb(a.name);
    row["trackCount"] = a.trackCount;
    row["albumCount"] = a.albumCount;
    row["cover"] = cover;
    row["subtitle"] = songsText(a.trackCount);
    return row;
}

} // namespace

// ---------------------------------------------------------------- refresh

void LibraryController::refresh() {
    recentlyAdded_->setRows(trackRows(db_->recentlyAdded(8)));
    recentlyPlayed_->setRows(trackRows(db_->recentlyPlayed(12)));
    mostPlayed_->setRows(trackRows(db_->mostPlayed(8)));
    songs_->setRows(trackRows(db_->allTracks(kSongsLimit)));

    QVector<QVariantMap> albumRows;
    for (const auto& a : db_->albums()) {
        albumRows.push_back(albumRow(a, coverUrl(a.coverPath)));
    }
    albums_->setRows(std::move(albumRows));

    QVector<QVariantMap> artistRows;
    for (const auto& a : db_->artists()) {
        artistRows.push_back(artistRow(a, coverUrl(a.coverPath)));
    }
    artists_->setRows(std::move(artistRows));

    // Sidebar: "Liked Songs" first, then the user's playlists.
    QVector<QVariantMap> lists;
    {
        QVariantMap liked;
        liked["id"] = -1;
        liked["title"] = tr("Liked Songs");
        liked["subtitle"] = songsText(db_->likedCount());
        liked["cover"] = QString();
        liked["icon"] = QStringLiteral("heart");
        lists.push_back(liked);
    }
    for (const auto& p : db_->playlists()) {
        QVariantMap row;
        row["id"] = static_cast<qlonglong>(p.id);
        row["title"] = fromDb(p.name);
        row["subtitle"] = songsText(p.trackCount);
        row["cover"] = coverUrl(p.coverPath);
        row["icon"] = QStringLiteral("note");
        lists.push_back(row);
    }
    playlistGrid_->setRows(lists);
    playlists_->setRows(std::move(lists));

    // "Made for you": local mixes built from the library itself.
    const auto firstCover = [](const std::vector<LibraryTrack>& tracks) {
        return tracks.empty() ? QString() : coverUrl(tracks.front().path);
    };
    QVector<QVariantMap> mixes;
    auto addMix = [&](const char* kind, const QString& title, const QString& subtitle, const QString& cover) {
        QVariantMap m;
        m["kind"] = QString::fromLatin1(kind);
        m["title"] = title;
        m["subtitle"] = subtitle;
        m["cover"] = cover;
        mixes.push_back(m);
    };
    if (hasMusic()) {
        addMix("daily", tr("Daily Mix"), tr("A fresh shuffle"), firstCover(db_->randomTracks(1)));
        addMix("mostPlayed", tr("Most Played"), tr("Your favourites"), firstCover(db_->mostPlayed(1)));
        addMix("recentlyAdded", tr("New Arrivals"), tr("Recently added"), firstCover(db_->recentlyAdded(1)));
        addMix("liked", tr("Liked Songs"), songsText(db_->likedCount()), firstCover(db_->likedTracks()));
    }
    mixes_->setRows(std::move(mixes));

    // Suggestions (songs not played yet, from artists you play most; a new pick each day) and the
    // "where is it stored" view of every music folder.
    {
        const auto everything = db_->allTracks();
        const auto seed = static_cast<std::uint64_t>(QDate::currentDate().toJulianDay());
        suggestions_->setRows(trackRows(lyric::core::pickSuggestions(everything, 8, seed)));

        QVariantList locations;
        for (const std::string& root : db_->folders()) {
            const auto groups = lyric::core::groupTracksByFolder(root, everything);
            if (groups.empty()) {
                continue;
            }
            QVariantList items;
            int total = 0;
            for (const auto& g : groups) {
                QVariantMap item;
                item["kind"] = QStringLiteral("folder");
                item["title"] = fromDb(g.name);
                item["subtitle"] = g.recursive ? songsText(g.trackCount) : tr("%1 loose").arg(songsText(g.trackCount));
                item["cover"] = coverUrl(g.firstTrackPath);
                item["path"] = fromDb(g.path);
                item["recursive"] = g.recursive;
                items << item;
                total += g.trackCount;
            }
            QVariantMap location;
            location["path"] = fromDb(root);
            location["name"] = fromDb(lyric::core::folderLeafName(root));
            location["kind"] = QStringLiteral("music");
            location["count"] = total;
            location["items"] = items;
            locations << location;
        }
        musicLocations_ = locations;
    }

    QVector<QVariantMap> searches;
    for (const std::string& q : db_->recentSearches(8)) {
        QVariantMap row;
        row["text"] = fromDb(q);
        searches.push_back(row);
    }
    recentSearches_->setRows(std::move(searches));

    if (!searchQuery_.trimmed().isEmpty()) {
        search(searchQuery_);
    }
    reloadDetail();
    emit libraryChanged();
    emit likesChanged();
}

void LibraryController::refreshRecent() {
    recentlyAdded_->setRows(trackRows(db_->recentlyAdded(8)));
    emit libraryChanged();
}

// ---------------------------------------------------------------- scanning

void LibraryController::addFolder(const QUrl& folder) {
    const QString local = folder.isLocalFile() ? folder.toLocalFile() : folder.toString();
    if (local.isEmpty()) {
        return;
    }
    db_->addFolder(toDb(QDir::cleanPath(local)));
    emit libraryChanged();
    startScan();
}

void LibraryController::removeFolder(const QString& folder) {
    db_->removeFolder(toDb(folder));
    refresh();
}

void LibraryController::rescan() {
    startScan();
}

void LibraryController::cancelScan() {
    cancelRequested_ = true;
}

void LibraryController::startScan() {
    if (scanning_) {
        scanAgain_ = true;
        return;
    }
    const std::vector<std::string> folders = db_->folders();
    if (folders.empty()) {
        return;
    }
    if (scanThread_.joinable()) {
        scanThread_.join();
    }
    cancelRequested_ = false;
    scanning_ = true;
    scanProgress_ = 0.0;
    scanStatus_ = tr("Looking for music...");
    emit scanningChanged();
    emit scanProgressChanged();

    scanThread_ = std::thread([this, folders]() {
        int added = 0, updated = 0, removed = 0, failed = 0;
        bool cancelled = false;
        const int folderCount = static_cast<int>(folders.size());
        for (int i = 0; i < folderCount && !cancelRequested_; ++i) {
            auto lastPost = std::chrono::steady_clock::now();
            const lyric::core::ScanResult r = lyric::core::scanFolder(
                *db_, folders[static_cast<std::size_t>(i)],
                [&](const lyric::core::ScanProgress& p) {
                    const auto now = std::chrono::steady_clock::now();
                    if (now - lastPost < std::chrono::milliseconds(80) && p.filesSeen < p.filesTotal) {
                        return;
                    }
                    lastPost = now;
                    const int total = std::max(1, p.filesTotal);
                    // Spread the bar over all folders: folder i fills slice i of folderCount.
                    const int seenScaled = static_cast<int>(1000.0 * (i + static_cast<double>(p.filesSeen) / total) / folderCount);
                    QMetaObject::invokeMethod(this, "onScanProgress", Qt::QueuedConnection, Q_ARG(int, seenScaled),
                                              Q_ARG(int, 1000), Q_ARG(QString, fromDb(p.currentFile)));
                },
                &cancelRequested_);
            added += r.added;
            updated += r.updated;
            removed += r.removed;
            failed += r.failed;
            cancelled = cancelled || r.cancelled;
        }
        QMetaObject::invokeMethod(this, "onScanFinished", Qt::QueuedConnection, Q_ARG(int, added), Q_ARG(int, updated),
                                  Q_ARG(int, removed), Q_ARG(int, failed), Q_ARG(bool, cancelled || cancelRequested_));
    });
}

void LibraryController::onScanProgress(int seen, int total, const QString& file) {
    scanProgress_ = total > 0 ? static_cast<double>(seen) / total : 0.0;
    scanStatus_ = tr("Scanning: %1").arg(QFileInfo(file).completeBaseName());
    emit scanProgressChanged();

    // Show what has been found so far, without redoing every list on every file.
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (now - lastScanRefreshMs_ > 1500) {
        lastScanRefreshMs_ = now;
        refreshRecent();
    }
}

void LibraryController::onScanFinished(int added, int updated, int removed, int failed, bool cancelled) {
    scanning_ = false;
    scanProgress_ = 1.0;
    if (scanThread_.joinable()) {
        scanThread_.join();
    }

    QStringList parts;
    if (added > 0) parts << tr("added %n song(s)", nullptr, added);
    if (updated > 0) parts << tr("updated %n song(s)", nullptr, updated);
    if (removed > 0) parts << tr("removed %n song(s)", nullptr, removed);
    QString summary = parts.isEmpty() ? tr("Library is up to date") : parts.join(QStringLiteral(", "));
    if (!parts.isEmpty()) {
        summary[0] = summary[0].toUpper();
    }
    if (failed > 0) {
        summary += tr(" (%n file(s) could not be read)", nullptr, failed);
    }
    if (cancelled) {
        summary = tr("Scan stopped");
    }
    lastScanSummary_ = summary;
    scanStatus_.clear();

    emit scanningChanged();
    emit scanProgressChanged();
    refresh();

    // A running whole-library shuffle picks up new songs (and drops removed ones) without losing its history.
    if (player_ && (added > 0 || removed > 0)) {
        const QString key = player_->contextKey();
        if (key == QLatin1String("library") || key == QLatin1String("autoplay:library")) {
            player_->refreshContext(key, pathsOf(db_->allTracks()));
        }
    }

    if (scanAgain_) {
        scanAgain_ = false;
        startScan();
    }
}

// ---------------------------------------------------------------- search

void LibraryController::search(const QString& query) {
    searchQuery_ = query;
    const QString trimmed = query.trimmed();
    if (trimmed.isEmpty()) {
        searchSongs_->setRows({});
        searchArtists_->setRows({});
        searchAlbums_->setRows({});
        emit searchChanged();
        return;
    }
    const lyric::core::LibrarySearchResults found = db_->search(toDb(trimmed));
    searchSongs_->setRows(trackRows(found.tracks));

    QVector<QVariantMap> artistRows;
    for (const auto& a : found.artists) {
        artistRows.push_back(artistRow(a, coverUrl(a.coverPath)));
    }
    searchArtists_->setRows(std::move(artistRows));

    QVector<QVariantMap> albumRows;
    for (const auto& a : found.albums) {
        albumRows.push_back(albumRow(a, coverUrl(a.coverPath)));
    }
    searchAlbums_->setRows(std::move(albumRows));
    emit searchChanged();
}

void LibraryController::commitSearch(const QString& query) {
    const QString trimmed = query.trimmed();
    if (trimmed.isEmpty()) {
        return;
    }
    db_->recordSearch(toDb(trimmed));
    QVector<QVariantMap> searches;
    for (const std::string& q : db_->recentSearches(8)) {
        QVariantMap row;
        row["text"] = fromDb(q);
        searches.push_back(row);
    }
    recentSearches_->setRows(std::move(searches));
}

void LibraryController::clearSearchHistory() {
    db_->clearSearches();
    recentSearches_->setRows({});
}

// ---------------------------------------------------------------- playing

QStringList LibraryController::pathsOf(const std::vector<LibraryTrack>& tracks) const {
    QStringList paths;
    paths.reserve(static_cast<qsizetype>(tracks.size()));
    for (const LibraryTrack& t : tracks) {
        paths << fromDb(t.path);
    }
    return paths;
}

void LibraryController::playTracks(const QString& contextKey, const std::vector<LibraryTrack>& tracks, bool shuffled) {
    if (player_ && !tracks.empty()) {
        // The player shuffles with the context's persistent deck, so "Shuffle" never repeats a song early.
        player_->playContext(contextKey, pathsOf(tracks), -1, shuffled ? 1 : -1);
    }
}

void LibraryController::playModelRow(QObject* model, int row) {
    auto* records = qobject_cast<RecordListModel*>(model);
    if (!records || !player_ || row < 0 || row >= records->rowCount()) {
        return;
    }
    QStringList paths;
    int start = 0;
    for (int i = 0; i < records->rowCount(); ++i) {
        const QString p = records->rows()[i].value("path").toString();
        if (i == row) {
            start = static_cast<int>(paths.size());
        }
        if (!p.isEmpty()) {
            paths << p;
        }
    }
    if (!paths.isEmpty()) {
        player_->playContext(QStringLiteral("list"), paths, std::min<int>(start, static_cast<int>(paths.size()) - 1), -1);
    }
}

void LibraryController::playPath(const QString& path) {
    if (player_ && !path.isEmpty()) {
        player_->playPaths({path});
    }
}

QStringList LibraryController::similarPaths(const QString& path, int count) const {
    const std::vector<LibraryTrack> all = db_->allTracks();
    // What the player has measured of songs it has played (tempo, energy) improves the match.
    std::unordered_map<std::string, std::pair<double, double>> measured;
    for (const lyric::core::PlayRecord& r : player_->listening().records()) {
        if (r.bpm > 0.0) measured[r.id] = {r.bpm, r.energy};
    }
    auto featuresOf = [&](const LibraryTrack& t) {
        lyric::core::TrackFeatures f;
        f.id = t.path;
        f.title = t.title;
        f.artist = t.artist;
        f.genre = lyric::core::canonicalGenre(t.genre);
        f.year = t.year;
        const auto m = measured.find(fromDb(t.path).toStdString());
        if (m != measured.end()) {
            f.bpm = m->second.first;
            f.energy = m->second.second;
        }
        return f;
    };
    const std::string seedPath = toDb(path);
    const auto seedIt = std::find_if(all.begin(), all.end(), [&](const LibraryTrack& t) { return t.path == seedPath; });
    if (seedIt == all.end()) {
        return {};
    }
    std::vector<lyric::core::TrackFeatures> pool;
    pool.reserve(all.size());
    for (const LibraryTrack& t : all) pool.push_back(featuresOf(t));
    lyric::core::SimilarityOptions options;
    options.count = static_cast<std::size_t>(count);
    options.seed = QRandomGenerator::global()->generate64();
    QStringList paths;
    for (const std::string& id : lyric::core::pickSimilar(featuresOf(*seedIt), pool, options)) paths << fromDb(id);
    return paths;
}

void LibraryController::playSimilar(const QString& path) {
    if (!player_ || path.isEmpty()) {
        return;
    }
    QStringList paths = similarPaths(path, 40);
    if (paths.isEmpty()) {
        playPath(path);
        return;
    }
    paths.prepend(path);
    player_->playContext(QStringLiteral("similar:") + path, paths, 0, -1);
    emit message(tr("Playing songs like this one"));
}

void LibraryController::enqueuePath(const QString& path) {
    if (player_ && !path.isEmpty()) {
        player_->enqueuePaths({path});
        emit message(tr("Added to queue"));
    }
}

void LibraryController::playAlbum(const QString& album, const QString& artist, bool shuffled) {
    playTracks(QStringLiteral("album:%1|%2").arg(artist, album), db_->tracksOfAlbum(toDb(album), toDb(artist)), shuffled);
}

void LibraryController::playArtist(const QString& artist, bool shuffled) {
    playTracks(QStringLiteral("artist:%1").arg(artist), db_->tracksOfArtist(toDb(artist)), shuffled);
}

void LibraryController::playPlaylist(qint64 id, bool shuffled) {
    playTracks(QStringLiteral("playlist:%1").arg(id), db_->playlistTracks(id), shuffled);
}

void LibraryController::playLiked(bool shuffled) {
    playTracks(QStringLiteral("liked"), db_->likedTracks(), shuffled);
}

void LibraryController::playNextPath(const QString& path) {
    if (player_ && !path.isEmpty()) {
        player_->playNext(path);
    }
}

void LibraryController::playLibraryShuffled() {
    playTracks(QStringLiteral("library"), db_->allTracks(), true);
}

int LibraryController::artistSongCount(const QString& artist) const {
    return static_cast<int>(db_->tracksOfArtist(toDb(artist)).size());
}

void LibraryController::playMix(const QString& kind) {
    if (kind == QLatin1String("daily")) {
        playLibraryShuffled();  // the whole library, through its persistent non-repeating deck
    } else if (kind == QLatin1String("mostPlayed")) {
        playTracks(QStringLiteral("mix:mostPlayed"), db_->mostPlayed(50), false);
    } else if (kind == QLatin1String("recentlyAdded")) {
        playTracks(QStringLiteral("mix:recentlyAdded"), db_->recentlyAdded(50), false);
    } else if (kind == QLatin1String("liked")) {
        playLiked(false);
    }
}

void LibraryController::playDetail(bool shuffled) {
    if (detailKind_ == QLatin1String("album")) {
        playAlbum(detailAlbum_, detailArtist_, shuffled);
    } else if (detailKind_ == QLatin1String("artist")) {
        playArtist(detailArtist_, shuffled);
    } else if (detailKind_ == QLatin1String("playlist")) {
        playPlaylist(detailId_, shuffled);
    } else if (detailKind_ == QLatin1String("liked")) {
        playLiked(shuffled);
    } else if (detailKind_ == QLatin1String("folder")) {
        playTracks(QStringLiteral("folder:") + detailFolder_, folderTracks(detailFolder_, detailFolderRecursive_), shuffled);
    }
}

// ---------------------------------------------------------------- detail views

void LibraryController::setDetail(const QString& kind, const QString& title, const QString& subtitle,
                                  const QString& coverPath, qint64 id) {
    detailKind_ = kind;
    detailTitle_ = title;
    detailSubtitle_ = subtitle;
    detailCover_ = coverPath.isEmpty() ? QString() : CoverImageProvider::urlForPath(coverPath);
    detailId_ = id;
    emit detailChanged();
}

void LibraryController::openAlbum(const QString& album, const QString& artist) {
    detailAlbum_ = album;
    detailArtist_ = artist;
    reloadDetail();
    // reloadDetail() only refreshes an open view, so open it explicitly:
    const auto tracks = db_->tracksOfAlbum(toDb(album), toDb(artist));
    detailTracks_->setRows(trackRows(tracks));
    int year = 0;
    for (const auto& t : tracks) year = std::max(year, t.year);
    QString sub = artist;
    if (year > 0) sub += QStringLiteral(" \u2022 %1").arg(year);
    sub += QStringLiteral(" \u2022 ") + songsText(static_cast<int>(tracks.size()));
    setDetail(QStringLiteral("album"), album, sub, tracks.empty() ? QString() : fromDb(tracks.front().path), 0);
}

std::vector<lyric::core::LibraryTrack> LibraryController::folderTracks(const QString& folder, bool recursive) const {
    const std::string root = toDb(folder);
    std::size_t rootLen = root.size();
    while (rootLen > 1 && (root[rootLen - 1] == '/' || root[rootLen - 1] == '\\')) {
        --rootLen;
    }
    std::vector<lyric::core::LibraryTrack> out;
    for (const auto& t : db_->allTracks()) {
        if (!lyric::core::isUnderFolder(t.path, root)) {
            continue;
        }
        if (!recursive && t.path.find_first_of("/\\", rootLen + 1) != std::string::npos) {
            continue;  // inside a sub-folder
        }
        out.push_back(t);
    }
    return out;
}

void LibraryController::openFolder(const QString& folder, bool recursive) {
    detailFolder_ = folder;
    detailFolderRecursive_ = recursive;
    const auto tracks = folderTracks(folder, recursive);
    detailTracks_->setRows(trackRows(tracks));
    const QString name = fromDb(lyric::core::folderLeafName(toDb(folder)));
    setDetail(QStringLiteral("folder"), name, QDir::toNativeSeparators(folder) + QStringLiteral(" \u2022 ") + songsText(static_cast<int>(tracks.size())),
              tracks.empty() ? QString() : fromDb(tracks.front().path), 0);
}

void LibraryController::playFolder(const QString& folder, bool recursive, bool shuffled) {
    playTracks(QStringLiteral("folder:") + folder, folderTracks(folder, recursive), shuffled);
}

void LibraryController::clearFilters() {
    for (RecordListModel* model : {recentlyAdded_, recentlyPlayed_, mostPlayed_, mixes_, albums_, artists_, songs_, playlistGrid_,
                                   suggestions_, searchSongs_, searchArtists_, searchAlbums_, detailTracks_}) {
        model->setFilterText(QString());
    }
}

void LibraryController::openArtist(const QString& artist) {
    detailArtist_ = artist;
    detailAlbum_.clear();
    const auto tracks = db_->tracksOfArtist(toDb(artist));
    detailTracks_->setRows(trackRows(tracks));
    setDetail(QStringLiteral("artist"), artist, songsText(static_cast<int>(tracks.size())),
              tracks.empty() ? QString() : fromDb(tracks.front().path), 0);
}

void LibraryController::openPlaylist(qint64 id) {
    if (id == -1) {
        const auto tracks = db_->likedTracks();
        detailTracks_->setRows(trackRows(tracks));
        setDetail(QStringLiteral("liked"), tr("Liked Songs"), songsText(static_cast<int>(tracks.size())),
                  tracks.empty() ? QString() : fromDb(tracks.front().path), -1);
        return;
    }
    QString name;
    for (const auto& p : db_->playlists()) {
        if (p.id == id) {
            name = fromDb(p.name);
        }
    }
    const auto tracks = db_->playlistTracks(id);
    detailTracks_->setRows(trackRows(tracks));
    setDetail(QStringLiteral("playlist"), name, songsText(static_cast<int>(tracks.size())),
              tracks.empty() ? QString() : fromDb(tracks.front().path), id);
}

void LibraryController::closeDetail() {
    detailKind_.clear();
    detailTracks_->setRows({});
    emit detailChanged();
}

void LibraryController::reloadDetail() {
    if (detailKind_.isEmpty()) {
        return;
    }
    if (detailKind_ == QLatin1String("album")) {
        const auto tracks = db_->tracksOfAlbum(toDb(detailAlbum_), toDb(detailArtist_));
        detailTracks_->setRows(trackRows(tracks));
    } else if (detailKind_ == QLatin1String("artist")) {
        detailTracks_->setRows(trackRows(db_->tracksOfArtist(toDb(detailArtist_))));
    } else if (detailKind_ == QLatin1String("liked")) {
        detailTracks_->setRows(trackRows(db_->likedTracks()));
    } else if (detailKind_ == QLatin1String("folder")) {
        detailTracks_->setRows(trackRows(folderTracks(detailFolder_, detailFolderRecursive_)));
    } else if (detailKind_ == QLatin1String("playlist")) {
        const auto tracks = db_->playlistTracks(detailId_);
        detailTracks_->setRows(trackRows(tracks));
        detailSubtitle_ = songsText(static_cast<int>(tracks.size()));
        for (const auto& p : db_->playlists()) {
            if (p.id == detailId_) {
                detailTitle_ = fromDb(p.name);
            }
        }
        emit detailChanged();
    }
}

// ---------------------------------------------------------------- likes

void LibraryController::toggleLike(const QString& path) {
    if (path.isEmpty()) {
        return;
    }
    const auto track = db_->track(toDb(path));
    if (!track) {
        return;
    }
    db_->setLiked(track->path, !track->liked);
    emit likesChanged();
    refreshSoon_.start();
}

void LibraryController::toggleLikeCurrent() {
    if (player_) {
        toggleLike(player_->currentPath());
    }
}

bool LibraryController::isLiked(const QString& path) const {
    const auto track = db_->track(toDb(path));
    return track && track->liked;
}

// ---------------------------------------------------------------- playlists

qint64 LibraryController::createPlaylist(const QString& name) {
    const QString trimmed = name.trimmed().isEmpty() ? tr("New playlist") : name.trimmed();
    const qint64 id = db_->createPlaylist(toDb(trimmed));
    refresh();
    return id;
}

void LibraryController::renamePlaylist(qint64 id, const QString& name) {
    if (!name.trimmed().isEmpty()) {
        db_->renamePlaylist(id, toDb(name.trimmed()));
        refresh();
    }
}

void LibraryController::deletePlaylist(qint64 id) {
    if (detailKind_ == QLatin1String("playlist") && detailId_ == id) {
        closeDetail();
    }
    db_->deletePlaylist(id);
    refresh();
}

void LibraryController::addToPlaylist(qint64 id, const QString& path) {
    const bool added = db_->addToPlaylist(id, toDb(path));
    QString name;
    for (const auto& p : db_->playlists()) {
        if (p.id == id) {
            name = fromDb(p.name);
        }
    }
    emit message(added ? tr("Added to %1").arg(name) : tr("Already in %1").arg(name));
    refresh();
    refreshPlaylistContext(id);
}

void LibraryController::removeFromPlaylist(qint64 id, const QString& path) {
    db_->removeFromPlaylist(id, toDb(path));
    refresh();
    refreshPlaylistContext(id);
}

void LibraryController::refreshPlaylistContext(qint64 id) {
    if (player_) {
        const QString key = QStringLiteral("playlist:%1").arg(id);
        if (player_->contextKey() == key) {
            player_->refreshContext(key, pathsOf(db_->playlistTracks(id)));
        }
    }
}

} // namespace lyric::ui
