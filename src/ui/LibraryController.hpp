#pragma once

#include <QObject>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QUrl>

#include <atomic>
#include <memory>
#include <thread>

#include "PlayerController.hpp"
#include "RecordListModel.hpp"

#include "Lyric/core/LibraryDatabase.hpp"

namespace lyric::ui {

/// The music library as QML sees it: folders and scanning, the lists shown on
/// the Library / Search / Playlists screens, likes, playlists and search
/// history. It owns the SQLite database; scanning runs on its own thread and
/// the models are only touched on the GUI thread.
class LibraryController : public QObject {
    Q_OBJECT

    Q_PROPERTY(bool hasMusic READ hasMusic NOTIFY libraryChanged)
    Q_PROPERTY(int trackCount READ trackCount NOTIFY libraryChanged)
    Q_PROPERTY(QStringList folders READ folders NOTIFY libraryChanged)

    // Scanning
    Q_PROPERTY(bool scanning READ scanning NOTIFY scanningChanged)
    Q_PROPERTY(double scanProgress READ scanProgress NOTIFY scanProgressChanged)  // 0..1
    Q_PROPERTY(QString scanStatus READ scanStatus NOTIFY scanProgressChanged)
    Q_PROPERTY(QString lastScanSummary READ lastScanSummary NOTIFY scanningChanged)

    // Lists for the screens
    Q_PROPERTY(lyric::ui::RecordListModel* recentlyAdded READ recentlyAdded CONSTANT)
    Q_PROPERTY(lyric::ui::RecordListModel* recentlyPlayed READ recentlyPlayed CONSTANT)
    Q_PROPERTY(lyric::ui::RecordListModel* mostPlayed READ mostPlayed CONSTANT)
    Q_PROPERTY(lyric::ui::RecordListModel* mixes READ mixes CONSTANT)
    Q_PROPERTY(lyric::ui::RecordListModel* albums READ albums CONSTANT)
    Q_PROPERTY(lyric::ui::RecordListModel* artists READ artists CONSTANT)
    Q_PROPERTY(lyric::ui::RecordListModel* songs READ songs CONSTANT)
    Q_PROPERTY(lyric::ui::RecordListModel* playlists READ playlists CONSTANT)  // sidebar: "Liked Songs" first
    /// The same rows as `playlists`, for the Playlists screen's grid: the search box narrows this copy,
    /// so the sidebar and the "Add to playlist" menu keep listing every playlist.
    Q_PROPERTY(lyric::ui::RecordListModel* playlistGrid READ playlistGrid CONSTANT)
    Q_PROPERTY(lyric::ui::RecordListModel* suggestions READ suggestions CONSTANT)  // songs to try next (Discover)
    /// Where the music is stored: one entry per music folder, {path, name, kind: "music", count,
    /// items: [{kind: "folder", title, subtitle, cover, path, recursive}]} (Home).
    Q_PROPERTY(QVariantList musicLocations READ musicLocations NOTIFY libraryChanged)

    // Search
    Q_PROPERTY(QString searchQuery READ searchQuery NOTIFY searchChanged)
    Q_PROPERTY(lyric::ui::RecordListModel* searchSongs READ searchSongs CONSTANT)
    Q_PROPERTY(lyric::ui::RecordListModel* searchArtists READ searchArtists CONSTANT)
    Q_PROPERTY(lyric::ui::RecordListModel* searchAlbums READ searchAlbums CONSTANT)
    Q_PROPERTY(lyric::ui::RecordListModel* recentSearches READ recentSearches CONSTANT)

    // The album / artist / playlist currently opened
    Q_PROPERTY(lyric::ui::RecordListModel* detailTracks READ detailTracks CONSTANT)
    Q_PROPERTY(QString detailKind READ detailKind NOTIFY detailChanged)  // "", "album", "artist", "playlist", "liked", "folder"
    Q_PROPERTY(QString detailTitle READ detailTitle NOTIFY detailChanged)
    Q_PROPERTY(QString detailSubtitle READ detailSubtitle NOTIFY detailChanged)
    Q_PROPERTY(QString detailCover READ detailCover NOTIFY detailChanged)
    Q_PROPERTY(qint64 detailId READ detailId NOTIFY detailChanged)       // playlist id

    // Likes
    Q_PROPERTY(int likedCount READ likedCount NOTIFY likesChanged)
    Q_PROPERTY(bool currentLiked READ currentLiked NOTIFY likesChanged)  // is the playing song liked?

public:
    /// `databasePath` is a UTF-8 file path (":memory:" in tests). `player` may be null.
    LibraryController(PlayerController* player, const QString& databasePath, QObject* parent = nullptr);
    ~LibraryController() override;

    bool hasMusic() const;
    int trackCount() const;
    QStringList folders() const;
    bool scanning() const { return scanning_; }
    double scanProgress() const { return scanProgress_; }
    QString scanStatus() const { return scanStatus_; }
    QString lastScanSummary() const { return lastScanSummary_; }

    RecordListModel* recentlyAdded() const { return recentlyAdded_; }
    RecordListModel* recentlyPlayed() const { return recentlyPlayed_; }
    RecordListModel* mostPlayed() const { return mostPlayed_; }
    RecordListModel* mixes() const { return mixes_; }
    RecordListModel* albums() const { return albums_; }
    RecordListModel* artists() const { return artists_; }
    RecordListModel* songs() const { return songs_; }
    RecordListModel* playlists() const { return playlists_; }
    RecordListModel* playlistGrid() const { return playlistGrid_; }
    RecordListModel* suggestions() const { return suggestions_; }
    QVariantList musicLocations() const { return musicLocations_; }
    QString searchQuery() const { return searchQuery_; }
    RecordListModel* searchSongs() const { return searchSongs_; }
    RecordListModel* searchArtists() const { return searchArtists_; }
    RecordListModel* searchAlbums() const { return searchAlbums_; }
    RecordListModel* recentSearches() const { return recentSearches_; }
    RecordListModel* detailTracks() const { return detailTracks_; }
    QString detailKind() const { return detailKind_; }
    QString detailTitle() const { return detailTitle_; }
    QString detailSubtitle() const { return detailSubtitle_; }
    QString detailCover() const { return detailCover_; }
    qint64 detailId() const { return detailId_; }
    int likedCount() const;
    bool currentLiked() const;

    lyric::core::LibraryDatabase& database() { return *db_; }

public slots:
    // ---- Folders and scanning ----
    void addFolder(const QUrl& folder);
    void removeFolder(const QString& folder);
    void rescan();
    void cancelScan();

    // ---- Search ----
    void search(const QString& query);
    void commitSearch(const QString& query);  ///< remember it in "Recent Searches"
    void clearSearchHistory();

    // ---- Playing ----
    /// Plays `model`'s songs starting at `row` (the rest of the list follows).
    void playModelRow(QObject* model, int row);
    void playPath(const QString& path);
    /// Plays this song and then songs that go with it (same artist or genre, similar tempo and energy, near years),
    /// instead of the list it was picked from. Used when a song is chosen from search results.
    void playSimilar(const QString& path);
    void enqueuePath(const QString& path);
    void playNextPath(const QString& path);
    /// Shuffles the whole library with its persistent deck (no song repeats until all have played).
    void playLibraryShuffled();
    int artistSongCount(const QString& artist) const;
    void playAlbum(const QString& album, const QString& artist, bool shuffled = false);
    void playArtist(const QString& artist, bool shuffled = false);
    void playPlaylist(qint64 id, bool shuffled = false);
    void playLiked(bool shuffled = false);
    void playMix(const QString& kind);  ///< "daily", "mostPlayed", "recentlyAdded", "liked"
    void playDetail(bool shuffled = false);

    // ---- Opening detail views ----
    void openAlbum(const QString& album, const QString& artist);
    void openArtist(const QString& artist);
    void openPlaylist(qint64 id);  ///< id -1 = Liked Songs
    /// A folder of music as a detail view. `recursive` false = only the songs directly in it.
    void openFolder(const QString& folder, bool recursive = true);
    void playFolder(const QString& folder, bool recursive = true, bool shuffled = false);
    void closeDetail();

    // ---- Likes ----
    void toggleLike(const QString& path);
    void toggleLikeCurrent();
    bool isLiked(const QString& path) const;

    // ---- Playlists ----
    qint64 createPlaylist(const QString& name);
    void renamePlaylist(qint64 id, const QString& name);
    void deletePlaylist(qint64 id);
    void addToPlaylist(qint64 id, const QString& path);
    void removeFromPlaylist(qint64 id, const QString& path);

    /// Removes the search narrowing from every list (the search box was cleared or the screen changed).
    void clearFilters();

    /// Re-reads every list from the database (after a scan, a like, a play, ...).
    void refresh();
    /// "Show unplayable songs": songs whose file is missing are listed (dimmed) instead of hidden.
    void setShowUnplayable(bool show);
    bool showUnplayable() const { return showUnplayable_; }

signals:
    void libraryChanged();
    void scanningChanged();
    void scanProgressChanged();
    void searchChanged();
    void detailChanged();
    void likesChanged();
    void message(const QString& text);

private slots:
    void onScanProgress(int seen, int total, const QString& file);
    void onScanFinished(int added, int updated, int removed, int failed, bool cancelled);

private:
    /// Songs from the library that go with `path` (see core::pickSimilar); empty if `path` is not in the library.
    QStringList similarPaths(const QString& path, int count) const;
    bool showUnplayable_ = false;
    void startScan();
    void refreshRecent();
    void reloadDetail();
    void setDetail(const QString& kind, const QString& title, const QString& subtitle, const QString& coverPath, qint64 id);
    std::vector<lyric::core::LibraryTrack> folderTracks(const QString& folder, bool recursive) const;
    QVariantMap trackRow(const lyric::core::LibraryTrack& track, int number) const;
    QVector<QVariantMap> trackRows(const std::vector<lyric::core::LibraryTrack>& tracks) const;
    QStringList pathsOf(const std::vector<lyric::core::LibraryTrack>& tracks) const;
    void refreshPlaylistContext(qint64 id);
    static QString coverUrl(const std::string& path);
    void playTracks(const QString& contextKey, const std::vector<lyric::core::LibraryTrack>& tracks, bool shuffled);

    PlayerController* player_;
    std::unique_ptr<lyric::core::LibraryDatabase> db_;

    std::thread scanThread_;
    std::atomic<bool> cancelRequested_{false};
    bool scanning_ = false;
    bool scanAgain_ = false;  // a folder was added while scanning: scan once more afterwards
    double scanProgress_ = 0.0;
    QString scanStatus_;
    QString lastScanSummary_;

    RecordListModel* recentlyAdded_;
    RecordListModel* recentlyPlayed_;
    RecordListModel* mostPlayed_;
    RecordListModel* mixes_;
    RecordListModel* albums_;
    RecordListModel* artists_;
    RecordListModel* songs_;
    RecordListModel* playlists_;
    RecordListModel* playlistGrid_;
    RecordListModel* suggestions_;
    QVariantList musicLocations_;
    QString detailFolder_;
    bool detailFolderRecursive_ = true;
    RecordListModel* searchSongs_;
    RecordListModel* searchArtists_;
    RecordListModel* searchAlbums_;
    RecordListModel* recentSearches_;
    RecordListModel* detailTracks_;

    QString searchQuery_;
    QString detailKind_;
    QString detailTitle_;
    QString detailSubtitle_;
    QString detailCover_;
    qint64 detailId_ = 0;
    QString detailAlbum_;
    QString detailArtist_;

    QTimer refreshSoon_;   // coalesces bursts of changes (plays, scan progress) into one refresh
    qint64 lastScanRefreshMs_ = 0;
};

} // namespace lyric::ui
