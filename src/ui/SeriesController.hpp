#pragma once

#include <QObject>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>

#include "Lyric/core/SettingsStore.hpp"
#include "Lyric/series/SeriesLibrary.hpp"

#include <atomic>
#include <memory>
#include <thread>

namespace lyric::ui {

class VideoController;

/// The Series screen's model: the video folders, the shows / seasons / episodes
/// found in them (with missing episodes and quality problems flagged), and
/// "play this episode / continue / next episode".
///
/// Scanning and probing run on a worker thread; the screen shows what it has
/// and updates when a scan finishes.
class SeriesController : public QObject {
    Q_OBJECT

    Q_PROPERTY(QStringList folders READ folders NOTIFY foldersChanged)
    Q_PROPERTY(bool scanning READ scanning NOTIFY scanningChanged)
    Q_PROPERTY(double scanProgress READ scanProgress NOTIFY scanningChanged)   // 0..1
    Q_PROPERTY(QString summary READ summary NOTIFY seriesChanged)             // "10 shows, 154 episodes, 7 missing"
    Q_PROPERTY(QVariantList shows READ shows NOTIFY seriesChanged)
    Q_PROPERTY(bool hasSeries READ hasSeries NOTIFY seriesChanged)
    /// Where the videos are stored: one entry per video folder, {path, name, kind: "video", count,
    /// items: [...]}. An item is {kind: "show", title, subtitle, name, resumePath} for a series or
    /// {kind: "movie", title, subtitle, path} for a video whose name is not an episode number (Home).
    Q_PROPERTY(QVariantList videoLocations READ videoLocations NOTIFY seriesChanged)

public:
    /// `settingsPath` keeps the folder list; `video` plays the episodes.
    SeriesController(VideoController* video, const QString& settingsPath, QObject* parent = nullptr);
    ~SeriesController() override;

    /// For tests: replace the probe (default: FFmpeg).
    void setProbe(lyric::series::SeriesLibrary::ProbeFunction probe);

    QStringList folders() const { return folders_; }
    bool scanning() const { return scanning_; }
    double scanProgress() const { return progress_; }
    QString summary() const { return summary_; }
    QVariantList shows() const { return shows_; }
    QVariantList videoLocations() const { return videoLocations_; }
    bool hasSeries() const { return !shows_.isEmpty(); }

    /// The detail of one show: {name, seasons: [{number, title, missingText, anomalyCount, rows: [...]}]}.
    /// A row is {kind: "episode", number, label, path, fileName, badges, problems, fraction}
    /// or {kind: "gap", text}.
    Q_INVOKABLE QVariantMap showDetail(const QString& name) const;

public slots:
    void addFolder(const QUrl& folder);
    void addFolderPath(const QString& path);
    void removeFolder(const QString& path);
    void rescan();
    void cancelScan();

    void playEpisode(const QString& path);
    /// Resumes the show where it was left (the most recently watched episode
    /// that is not finished), or starts at the first episode.
    void playShow(const QString& name);

    /// For tests: waits for a running scan to end.
    void waitForScan();

signals:
    void foldersChanged();
    void scanningChanged();
    void seriesChanged();
    void message(const QString& text);

private:
    void loadFolders();
    void saveFolders();
    void startScan();
    void finishScan(std::shared_ptr<const lyric::series::SeriesSnapshot> snapshot);
    void rebuildCards();
    QString episodeLabel(const lyric::series::EpisodeEntry& e) const;
    QString subtitleFor(const QString& path) const;
    QString resumePathFor(const lyric::series::ShowEntry& show) const;

    VideoController* video_;
    lyric::core::SettingsStore store_;
    lyric::series::SeriesLibrary library_;
    QStringList folders_;

    std::shared_ptr<const lyric::series::SeriesSnapshot> snapshot_;
    QVariantList shows_;
    QVariantList videoLocations_;
    QString summary_;

    std::thread worker_;
    std::atomic<bool> cancel_{false};
    std::atomic<std::size_t> done_{0};
    std::atomic<std::size_t> total_{0};
    bool scanning_ = false;
    bool rescanQueued_ = false;
    double progress_ = 0.0;
};

} // namespace lyric::ui
