#include "PlayerController.hpp"

#include "CoverImageProvider.hpp"
#include "LyricsModel.hpp"
#include "QueueModel.hpp"

#include "Lyric/core/KeyAnalyzer.hpp"
#include "Lyric/core/LibraryScanner.hpp"
#include "Lyric/core/Lyrics.hpp"
#include "Lyric/core/PathUtil.hpp"
#include "Lyric/visual/KMeans.hpp"

#include <QDirIterator>
#include <QFileInfo>
#include <QImage>
#include <QSet>
#include <QStringList>

#include <algorithm>
#include <cmath>

namespace lyric::ui {

namespace {

using lyric::core::TransportSnapshot;

constexpr int kPollIntervalMs = 16;          // ~60 Hz
constexpr int kQueueSyncEveryTicks = 4;      // the upcoming list is checked every ~64 ms
constexpr int kAnalysisPollEveryTicks = 15;  // ~4 times a second while waiting
constexpr double kRestartThresholdSeconds = 3.0;
constexpr std::size_t kMaxHistory = 500;

// Engine paths are UTF-8 on every platform (PathUtil.hpp).
QString fromEngine(const std::string& path) {
    return QString::fromUtf8(path.c_str(), static_cast<qsizetype>(path.size()));
}

std::string toEngine(const QString& path) {
    const QByteArray utf8 = path.toUtf8();
    return std::string(utf8.constData(), static_cast<std::size_t>(utf8.size()));
}

bool isAudioFile(const QString& path) {
    return lyric::core::hasAudioExtension(lyric::core::pathFromUtf8(toEngine(path)));
}

} // namespace

PlayerController::PlayerController(std::unique_ptr<lyric::core::AudioEngine> engine, double sampleRate, int channels,
                                   QObject* parent)
    : QObject(parent),
      engine_(engine ? std::move(engine) : std::make_unique<lyric::core::AudioEngine>()),
      analysis_(std::make_shared<lyric::core::TrackAnalysisCache>()),
      lyrics_(new LyricsModel(this)),
      queue_(new QueueModel(this)) {
    engine_->prepare(sampleRate, channels);

    timer_.setTimerType(Qt::PreciseTimer);
    timer_.setInterval(kPollIntervalMs);
    connect(&timer_, &QTimer::timeout, this, &PlayerController::refresh);
    timer_.start();
}

PlayerController::~PlayerController() {
    timer_.stop();
    engine_->stop();
}

double PlayerController::volume() const {
    return static_cast<double>(engine_->volume());
}

void PlayerController::setVolume(double volume) {
    const float clamped = static_cast<float>(std::clamp(volume, 0.0, 1.0));
    if (clamped == engine_->volume()) {
        return;
    }
    engine_->setVolume(clamped);
    emit volumeChanged();
}

// ---------------------------------------------------------------- commands

bool PlayerController::toEnginePaths(const QList<QUrl>& urls, std::vector<std::string>& out) {
    QStringList files;
    for (const QUrl& url : urls) {
        if (!url.isLocalFile()) {
            continue;
        }
        const QString local = url.toLocalFile();
        const QFileInfo info(local);
        if (info.isDir()) {
            QStringList inFolder;
            QDirIterator it(local, QDir::Files, QDirIterator::Subdirectories);
            while (it.hasNext()) {
                const QString file = it.next();
                if (isAudioFile(file)) {
                    inFolder << file;
                }
            }
            inFolder.sort(Qt::CaseInsensitive);  // album order for the usual "01 - Title" naming
            files << inFolder;
        } else if (info.isFile() && isAudioFile(local)) {
            files << local;
        }
    }

    for (const QString& file : files) {
        out.push_back(toEngine(file));
    }

    if (out.empty() && !urls.isEmpty()) {
        setNotice(tr("No playable audio files found."));
    } else {
        setNotice({});
    }
    return !out.empty();
}

void PlayerController::playFiles(const QList<QUrl>& urls) {
    std::vector<std::string> order;
    if (!toEnginePaths(urls, order)) {
        return;
    }
    history_.clear();
    suppressHistoryPush_ = false;
    engine_->playOrder(order);
}

void PlayerController::enqueueFiles(const QList<QUrl>& urls) {
    std::vector<std::string> paths;
    if (!toEnginePaths(urls, paths)) {
        return;
    }
    if (!engine_->isRunning()) {
        history_.clear();
        engine_->playOrder(paths);
        return;
    }
    for (const std::string& path : paths) {
        engine_->enqueue(path);
    }
}

void PlayerController::playPaths(const QStringList& paths) {
    std::vector<std::string> order;
    order.reserve(static_cast<std::size_t>(paths.size()));
    for (const QString& p : paths) {
        order.push_back(toEngine(p));
    }
    if (order.empty()) {
        return;
    }
    history_.clear();
    suppressHistoryPush_ = false;
    setNotice({});
    engine_->playOrder(order);
}

void PlayerController::enqueuePaths(const QStringList& paths) {
    if (paths.isEmpty()) {
        return;
    }
    if (!engine_->isRunning()) {
        playPaths(paths);
        return;
    }
    for (const QString& p : paths) {
        engine_->enqueue(toEngine(p));
    }
}

QString PlayerController::currentPath() const {
    return fromEngine(currentPath_);
}

void PlayerController::togglePlay() {
    const lyric::core::TransportSnapshot snap = engine_->snapshot();
    using State = lyric::core::TransportSnapshot::State;
    switch (snap.state) {
        case State::Playing: pause(); break;
        case State::Paused: resume(); break;
        case State::Finished:
            if (!currentPath_.empty()) {
                engine_->playOrder({currentPath_});  // play the last track again
            }
            break;
        case State::Idle: break;
    }
}

void PlayerController::pause() {
    engine_->pause();
}

void PlayerController::resume() {
    engine_->resume();
}

void PlayerController::next() {
    engine_->skipToNext();
}

void PlayerController::previous() {
    if (currentPath_.empty()) {
        return;
    }
    if (position_ > kRestartThresholdSeconds || history_.empty()) {
        engine_->seek(0.0);
        return;
    }
    std::vector<std::string> order{history_.back(), currentPath_};
    history_.pop_back();
    const std::vector<std::string> upcoming = engine_->upcomingPaths();
    order.insert(order.end(), upcoming.begin(), upcoming.end());
    suppressHistoryPush_ = true;  // the track we leave is the next one in line, not a step back
    engine_->playOrder(order);
}

void PlayerController::seek(double seconds) {
    engine_->seek(seconds);
}

void PlayerController::playQueueRow(int row) {
    if (row <= 0) {
        return;  // row 0 is the track already playing
    }
    const std::vector<std::string> upcoming = engine_->upcomingPaths();
    const std::size_t first = static_cast<std::size_t>(row - 1);
    if (first >= upcoming.size()) {
        return;
    }
    engine_->playOrder(std::vector<std::string>(upcoming.begin() + static_cast<std::ptrdiff_t>(first), upcoming.end()));
}

void PlayerController::clearNotice() {
    setNotice({});
}

// ---------------------------------------------------------------- polling

void PlayerController::refresh() {
    using State = lyric::core::TransportSnapshot::State;
    const lyric::core::TransportSnapshot snap = engine_->snapshot();

    switch (snap.state) {
        case State::Idle: setState(QStringLiteral("idle")); break;
        case State::Playing: setState(QStringLiteral("playing")); break;
        case State::Paused: setState(QStringLiteral("paused")); break;
        case State::Finished: setState(QStringLiteral("finished")); break;
    }

    bool trackJustChanged = false;
    if (snap.trackSerial != 0 && snap.trackSerial != serial_) {
        serial_ = snap.trackSerial;
        onTrackChanged(snap.trackPath);
        if (snap.durationSeconds > 0.0) {
            duration_ = snap.durationSeconds;
        }
        trackJustChanged = true;
        emit trackChanged();
    }

    if (std::abs(snap.positionSeconds - position_) > 0.0005) {
        position_ = snap.positionSeconds;
        emit positionChanged();
    }

    // Which lyric line is current (synced lyrics only).
    int index = -1;
    if (lyrics_->synced()) {
        index = lyric::core::currentLyricIndex(lyrics_->lyrics(), position_);
    }
    if (index != lyricIndex_) {
        lyricIndex_ = index;
        emit lyricIndexChanged();
    }

    // The "up next" list changes rarely; checking it every few ticks is plenty.
    if (trackJustChanged || (++analysisTicks_ % kQueueSyncEveryTicks) == 0) {
        syncQueue(engine_->upcomingPaths());
    }
    if (analysisState_ == QStringLiteral("pending") && (analysisTicks_ % kAnalysisPollEveryTicks) == 0) {
        pollAnalysis();
    }
}

void PlayerController::setState(const QString& state) {
    if (state == state_) {
        return;
    }
    state_ = state;
    emit stateChanged();
}

void PlayerController::setNotice(const QString& text) {
    if (text == notice_) {
        return;
    }
    notice_ = text;
    emit noticeChanged();
}

const PlayerController::Meta& PlayerController::metaFor(const std::string& path) {
    const auto found = metaCache_.find(path);
    if (found != metaCache_.end()) {
        return found->second;
    }
    Meta meta;
    if (const auto info = lyric::core::readMetadata(path)) {
        meta.title = QString::fromStdString(info->title);  // tag text is UTF-8
        meta.artist = QString::fromStdString(info->artist);
        meta.album = QString::fromStdString(info->album);
        meta.year = info->year;
        meta.durationSeconds = info->durationSeconds;
    } else {
        meta.title = QFileInfo(fromEngine(path)).completeBaseName();
    }
    return metaCache_.emplace(path, std::move(meta)).first->second;
}

void PlayerController::onTrackChanged(const std::string& newPath) {
    if (!currentPath_.empty() && !suppressHistoryPush_) {
        history_.push_back(currentPath_);
        if (history_.size() > kMaxHistory) {
            history_.erase(history_.begin());
        }
    }
    suppressHistoryPush_ = false;
    currentPath_ = newPath;

    // Tags. (Read again here, not only through the cache, for the embedded lyrics.)
    const auto info = lyric::core::readMetadata(newPath);
    const Meta& meta = metaFor(newPath);
    title_ = meta.title;
    artist_ = meta.artist;
    album_ = meta.album;
    year_ = meta.year;
    duration_ = meta.durationSeconds;

    // Artwork and the palette taken from it.
    const QString qpath = fromEngine(newPath);
    const QImage cover = CoverImageProvider::loadCover(qpath);
    coverUrl_ = cover.isNull() ? QUrl() : QUrl(CoverImageProvider::urlForPath(qpath));
    updatePalette(cover);

    // Lyrics: a .lrc beside the file, else the tag.
    const auto found = lyric::core::loadLyricsForTrack(newPath, info ? info->embeddedLyrics : std::string());
    if (found) {
        lyrics_->setLyrics(*found);
    } else {
        lyrics_->clear();
    }

    emit trackStarted(qpath);

    // Tempo / key / energy are worked out in the background.
    bpm_ = 0;
    keyName_.clear();
    energy_ = 0.0;
    analysisState_ = QStringLiteral("pending");
    analysis_->request(newPath);
    emit analysisChanged();
}

void PlayerController::updatePalette(const QImage& cover) {
    QVariantList colours;
    QColor accent;

    if (!cover.isNull()) {
        const QImage small = cover.scaled(96, 96, Qt::KeepAspectRatio, Qt::SmoothTransformation)
                                 .convertToFormat(QImage::Format_RGBA8888);
        const auto pixels = lyric::visual::samplePixelsRgba(small.constBits(), small.width(), small.height());
        const lyric::visual::PaletteResult result = lyric::visual::extractPalette(pixels);

        double bestScore = 0.0;
        for (const lyric::visual::Swatch& swatch : result.swatches) {
            const QColor colour(swatch.colour.r, swatch.colour.g, swatch.colour.b);
            colours << colour;
            // The accent should be a colour that is actually vivid and visible, not the
            // biggest swatch, which is usually a dull dark background.
            const double score = colour.hsvSaturationF() * (0.25 + colour.valueF()) * (swatch.share > 0.03 ? 1.0 : 0.0);
            if (score > bestScore && colour.hsvSaturationF() > 0.2 && colour.valueF() > 0.3) {
                bestScore = score;
                accent = colour;
            }
        }
    }

    const bool changed = colours != palette_ || accent != accent_;
    palette_ = colours;
    accent_ = accent;
    if (changed) {
        emit paletteChanged();
    }
}

void PlayerController::syncQueue(const std::vector<std::string>& upcoming) {
    if (queueShown_ && shownCurrent_ == currentPath_ && upcoming == shownUpcoming_) {
        return;
    }
    shownUpcoming_ = upcoming;
    shownCurrent_ = currentPath_;
    queueShown_ = true;

    QVector<QueueModel::Item> items;
    auto add = [&](const std::string& path, bool current) {
        const Meta& meta = metaFor(path);
        QueueModel::Item item;
        item.title = meta.title;
        item.artist = meta.artist;
        item.durationSeconds = meta.durationSeconds;
        item.cover = QUrl(CoverImageProvider::urlForPath(fromEngine(path)));
        item.current = current;
        items.push_back(std::move(item));
    };
    if (!currentPath_.empty()) {
        add(currentPath_, true);
    }
    for (const std::string& path : upcoming) {
        add(path, false);
    }
    queue_->setItems(std::move(items));
}

void PlayerController::pollAnalysis() {
    if (currentPath_.empty()) {
        return;
    }
    using State = lyric::core::TrackAnalysisCache::State;
    const State state = analysis_->state(currentPath_);
    if (state == State::Failed) {
        analysisState_ = QStringLiteral("failed");
        emit analysisChanged();
    } else if (state == State::Ready) {
        if (const auto result = analysis_->get(currentPath_)) {
            bpm_ = static_cast<int>(std::lround(result->bpm));
            keyName_.clear();
            if (result->openingKey && result->openingKey->confidence > 0.1) {
                keyName_ = QString::fromStdString(result->openingKey->key.name());
                keyName_.replace(QStringLiteral(" minor"), QStringLiteral(" Minor"));
                keyName_.replace(QStringLiteral(" major"), QStringLiteral(" Major"));
            }
            energy_ = result->energy;
            analysisState_ = QStringLiteral("ready");
            emit analysisChanged();
        }
    } else if (state == State::NotRequested) {
        analysis_->request(currentPath_);
    }
}

} // namespace lyric::ui
