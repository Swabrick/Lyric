#include "PlayerController.hpp"

#include "Lyric/core/MoodClassifier.hpp"

#include <QDateTime>
#include <filesystem>
#include <optional>
#include <set>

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
constexpr std::size_t kShownHistory = 200;  // played songs kept visible above the playing one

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
    engine_->setAnalysisCache(analysis_);  // Smart transitions and the info panel share one analysis
    engine_->setSkipRegistry(skipRegistry_);
    installFeeder(std::make_unique<lyric::core::ContextDeck>(":memory:"));

    timer_.setTimerType(Qt::PreciseTimer);
    timer_.setInterval(kPollIntervalMs);
    connect(&timer_, &QTimer::timeout, this, &PlayerController::refresh);
    timer_.start();
}

void PlayerController::setHistoryFile(const QString& path) {
    historyFile_ = path;
    log_.load(std::filesystem::path(path.toStdWString()));
    saveHistoryTimer_.setSingleShot(true);
    saveHistoryTimer_.setInterval(20000);
    connect(&saveHistoryTimer_, &QTimer::timeout, this, &PlayerController::flushHistory);
}

void PlayerController::flushHistory() {
    if (!historyFile_.isEmpty()) {
        log_.save(std::filesystem::path(historyFile_.toStdWString()));
    }
}

lyric::core::TasteSummary PlayerController::taste() const {
    lyric::core::TasteSummary summary;
    const std::int64_t now = QDateTime::currentSecsSinceEpoch();
    summary.artists = log_.topArtists(now, 12);
    summary.genres = log_.topGenres(now, 6);
    std::set<std::string> seen;
    for (const lyric::core::PlayRecord& r : log_.recents(14)) {
        if (!r.artist.empty() && seen.insert(r.artist).second) summary.recentArtists.push_back(r.artist);
        if (!r.title.empty()) summary.recentTitles.push_back(r.artist.empty() ? r.title : r.title + " " + r.artist);
    }
    return summary;
}

void PlayerController::setGenreHint(const QString& address, const QString& genre) {
    const std::string genreName = lyric::core::canonicalGenre(genre.toStdString());
    if (genreName.empty()) {
        return;
    }
    genreHints_[toEngine(address)] = genreName;
}

PlayerController::~PlayerController() {
    flushHistory();
    timer_.stop();
    if (feeder_) {
        feeder_->clearContext();  // tracks drawn but never heard go back into the deck
    }
    engine_->stop();
}

void PlayerController::installFeeder(std::unique_ptr<lyric::core::ContextDeck> deck) {
    feeder_.reset();  // holds a reference to the old deck
    deck_ = std::move(deck);
    feeder_ = std::make_unique<lyric::core::QueueFeeder>(*deck_);
    feeder_->setRepeat(lyric::core::RepeatMode::Off);
    setLibraryProvider(libraryProvider_);
}

void PlayerController::setShuffleStore(const QString& dbPath) {
    if (feeder_ && feeder_->hasContext()) {
        return;  // too late: a context is already running
    }
    auto deck = std::make_unique<lyric::core::ContextDeck>(toEngine(dbPath));
    if (!deck->isOpen()) {
        return;  // keep the in-memory deck; shuffle still works, it just is not remembered
    }
    const lyric::core::RepeatMode mode = feeder_->repeat();
    installFeeder(std::move(deck));
    feeder_->setRepeat(mode);
}

void PlayerController::setLibraryProvider(std::function<QStringList()> provider) {
    libraryProvider_ = std::move(provider);
    if (!feeder_) {
        return;
    }
    if (!libraryProvider_) {
        feeder_->setAutoplay(false, nullptr);
        return;
    }
    feeder_->setAutoplay(autoplay_, [this]() {
        std::vector<std::string> out;
        QStringList all;
        // The song the list ends with (or the one playing, when the list is still going).
        const std::string seed = feeder_ && !feeder_->lastPathOfContext().empty() ? feeder_->lastPathOfContext() : currentPath_;
        if (similarProvider_ && !seed.empty()) {
            all = similarProvider_(fromEngine(seed));  // songs like the one just heard
        }
        if (all.size() < 4) {
            all = libraryProvider_ ? libraryProvider_() : QStringList();  // a small library: everything
        }
        out.reserve(static_cast<std::size_t>(all.size()));
        for (const QString& p : all) {
            out.push_back(toEngine(p));
        }
        return out;
    });
}

// ---------------------------------------------------------------- play modes

void PlayerController::setShuffle(bool on) {
    if (on == shuffle_) {
        return;
    }
    shuffle_ = on;
    if (feeder_->hasContext()) {
        // Drop the waiting queue, switch the feeder and refill from the new source.
        const auto upcoming = engine_->upcomingPaths();
        const std::size_t ahead = upcoming.size() - std::min(upcoming.size(), engine_->queuedPaths().size());
        for (std::size_t i = 0; i < ahead; ++i) {
            feeder_->dropped(upcoming[i]);  // already mixed in: it will be heard, whatever happens
        }
        feeder_->discardPending();
        engine_->clearQueue();
        feeder_->setShuffle(on, currentPath_);
        topUp();
    }
    emit shuffleChanged();
    updateDeckSummary();
}

QString PlayerController::repeat() const {
    switch (feeder_->repeat()) {
        case lyric::core::RepeatMode::All: return QStringLiteral("all");
        case lyric::core::RepeatMode::One: return QStringLiteral("one");
        case lyric::core::RepeatMode::Off: break;
    }
    return QStringLiteral("off");
}

void PlayerController::setRepeat(const QString& mode) {
    using lyric::core::RepeatMode;
    const RepeatMode wanted = mode == QLatin1String("all") ? RepeatMode::All
                              : mode == QLatin1String("one") ? RepeatMode::One : RepeatMode::Off;
    if (wanted == feeder_->repeat()) {
        return;
    }
    feeder_->setRepeat(wanted);
    rebuildQueue();
    emit repeatChanged();
}

void PlayerController::setAutoplay(bool on) {
    if (on == autoplay_) {
        return;
    }
    autoplay_ = on;
    setLibraryProvider(libraryProvider_);
    emit autoplayChanged();
}

QString PlayerController::contextKey() const {
    return feeder_->hasContext() ? QString::fromStdString(feeder_->contextKey()) : QString();
}

void PlayerController::updateDeckSummary() {
    QString text;
    if (feeder_->hasContext() && feeder_->shuffle()) {
        const std::string key = feeder_->contextKey();
        const std::size_t left = deck_->unplayedCount(key) + deck_->pendingCount(key);
        const std::size_t total = left + deck_->playedCount(key);
        text = tr("%1 of %2 songs left in this shuffle").arg(left).arg(total);
    }
    if (text != deckSummary_) {
        deckSummary_ = text;
        emit deckChanged();
    }
}

/// Keeps the engine's queue topped up to kLookahead tracks from the current context.
void PlayerController::topUp() {
    if (!feeder_->hasContext() || !engine_->isRunning()) {
        return;
    }
    if (feeder_->contextIsOnline() && feeder_->remainingInOrder() <= 1) {
        const QString last = fromEngine(feeder_->lastPathOfContext());
        if (!last.isEmpty() && last != onlineLowFor_) {
            onlineLowFor_ = last;  // ask once per tail: the answer extends the list and moves the tail
            emit onlineQueueLow(last);
        }
    }
    const std::size_t want = feeder_->lookahead(kLookahead);
    const std::size_t have = engine_->upcomingPaths().size();
    if (have >= want) {
        return;
    }
    std::size_t needed = want - have;
    for (int round = 0; round < 8 && needed > 0; ++round) {  // explicit songs are skipped, so ask again for replacements
        const std::vector<std::string> taken = feeder_->take(needed, currentPath_);
        if (taken.empty()) {
            break;
        }
        for (const std::string& path : taken) {
            if (!allowExplicit_ && explicitPaths_.count(path) != 0) {
                feeder_->dropped(path);  // handled: it counts as passed over, not as waiting
                continue;
            }
            engine_->enqueue(path);
            --needed;
        }
        if (feeder_->lookahead(kLookahead) == 1 && feeder_->repeat() == lyric::core::RepeatMode::One) {
            break;
        }
    }
}

/// Throws the waiting queue away and refills it (after shuffle/repeat changes).
void PlayerController::rebuildQueue() {
    if (!feeder_->hasContext()) {
        return;
    }
    const auto upcoming = engine_->upcomingPaths();
    const std::size_t ahead = upcoming.size() - std::min(upcoming.size(), engine_->queuedPaths().size());
    for (std::size_t i = 0; i < ahead; ++i) {
        feeder_->dropped(upcoming[i]);
    }
    feeder_->discardPending();
    engine_->clearQueue();
    topUp();
}

void PlayerController::playContext(const QString& key, const QStringList& paths, int startRow, int shuffleMode) {
    if (paths.isEmpty()) {
        return;
    }
    if (shuffleMode >= 0 && (shuffleMode == 1) != shuffle_) {
        shuffle_ = shuffleMode == 1;
        emit shuffleChanged();
    }
    std::vector<std::string> list;
    list.reserve(static_cast<std::size_t>(paths.size()));
    for (const QString& p : paths) {
        list.push_back(toEngine(p));
    }
    feeder_->setContext(toEngine(key), std::move(list), startRow, shuffle_);
    const auto first = feeder_->firstTrack();
    if (!first) {
        return;
    }
    std::vector<std::string> order{*first};
    for (std::string& more : feeder_->take(feeder_->lookahead(kLookahead) - 1, *first)) {
        order.push_back(std::move(more));
    }
    history_.clear();
    suppressHistoryPush_ = false;
    setNotice({});
    engine_->playOrder(order);
    updateDeckSummary();
    emit deckChanged();
}

void PlayerController::resetShuffleHistory() {
    if (!feeder_->hasContext() || !feeder_->shuffle()) {
        emit message(tr("Shuffle history is cleared for the list that is shuffled; nothing is shuffled now."));
        return;
    }
    engine_->clearQueue();
    feeder_->resetHistory();
    if (!currentPath_.empty()) {
        feeder_->dropped(currentPath_);
    }
    topUp();
    updateDeckSummary();
    emit message(tr("Play history reset"));
}

void PlayerController::refreshContext(const QString& key, const QStringList& paths) {
    std::vector<std::string> list;
    list.reserve(static_cast<std::size_t>(paths.size()));
    for (const QString& p : paths) {
        list.push_back(toEngine(p));
    }
    if (feeder_->refreshMembers(toEngine(key), std::move(list))) {
        updateDeckSummary();
    }
}

int PlayerController::editableIndex(int row) const {
    row -= shownHistory_;  // rows above the playing song are songs that already played
    if (row < 1) {
        return -1;
    }
    const auto upcoming = engine_->upcomingPaths();
    const auto queued = engine_->queuedPaths();
    const std::size_t ahead = upcoming.size() - std::min(upcoming.size(), queued.size());
    const long index = static_cast<long>(row - 1) - static_cast<long>(ahead);
    return (index >= 0 && static_cast<std::size_t>(index) < queued.size()) ? static_cast<int>(index) : -1;
}

bool PlayerController::removeQueueRow(int row) {
    const int index = editableIndex(row);
    if (index < 0) {
        emit message(tr("That song is about to start"));
        return false;
    }
    const std::string path = engine_->queuedPaths()[static_cast<std::size_t>(index)];
    if (!engine_->removeQueued(static_cast<std::size_t>(index))) {
        return false;
    }
    feeder_->dropped(path);
    topUp();
    return true;
}

bool PlayerController::moveQueueRow(int from, int to) {
    const int a = editableIndex(from);
    const int b = editableIndex(to);
    if (a < 0 || b < 0) {
        return false;
    }
    return engine_->moveQueued(static_cast<std::size_t>(a), static_cast<std::size_t>(b));
}

void PlayerController::playNext(const QString& path) {
    if (path.isEmpty()) {
        return;
    }
    if (!engine_->isRunning()) {
        playContext(QStringLiteral("adhoc"), {path}, 0, -1);
        return;
    }
    engine_->insertQueued(0, toEngine(path));
    emit message(tr("Playing next"));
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
    QStringList paths;
    for (const std::string& p : order) {
        paths << fromEngine(p);
    }
    playContext(QStringLiteral("adhoc"), paths, 0, -1);
}

void PlayerController::enqueueFiles(const QList<QUrl>& urls) {
    std::vector<std::string> paths;
    if (!toEnginePaths(urls, paths)) {
        return;
    }
    if (!engine_->isRunning()) {
        QStringList list;
        for (const std::string& p : paths) {
            list << fromEngine(p);
        }
        playContext(QStringLiteral("adhoc"), list, 0, -1);
        return;
    }
    for (const std::string& path : paths) {
        engine_->enqueue(path);
    }
}

void PlayerController::setSkipRegions(const QString& address, const std::vector<lyric::core::SkipRegion>& regions) {
    skipRegistry_->set(toEngine(address), regions);
}

void PlayerController::playOnline(const QStringList& addresses) {
    onlineLowFor_.clear();
    playContext(QStringLiteral("online:session"), addresses, 0, 0);  // 0: not shuffled
    topUp();  // may ask for more right away when the list is short
}

void PlayerController::appendOnline(const QStringList& addresses) {
    if (!feeder_->contextIsOnline() || addresses.isEmpty()) {
        return;
    }
    std::vector<std::string> list;
    list.reserve(static_cast<std::size_t>(addresses.size()));
    for (const QString& a : addresses) {
        list.push_back(toEngine(a));
    }
    feeder_->appendPaths(list);
    topUp();
    updateDeckSummary();
    emit deckChanged();
}

void PlayerController::playPaths(const QStringList& paths) {
    playContext(QStringLiteral("adhoc"), paths, 0, -1);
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
                feeder_->clearContext();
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
    std::vector<std::string> order{*history_.popLast(), currentPath_};
    const std::vector<std::string> upcoming = engine_->upcomingPaths();
    order.insert(order.end(), upcoming.begin(), upcoming.end());
    suppressHistoryPush_ = true;  // the track we leave is the next one in line, not a step back
    engine_->playOrder(order);
}

void PlayerController::seek(double seconds) {
    engine_->seek(seconds);
}

void PlayerController::playQueueRow(int row) {
    if (row < shownHistory_) {
        // A song that already played: go back to it. It plays first, then everything that played after it,
        // the song we leave, and what was waiting.
        const std::size_t firstShown = history_.size() - static_cast<std::size_t>(shownHistory_);
        std::vector<std::string> order = history_.rewindTo(firstShown + static_cast<std::size_t>(std::max(row, 0)));
        if (order.empty()) {
            return;
        }
        if (!currentPath_.empty()) {
            order.push_back(currentPath_);
        }
        const std::vector<std::string> waiting = engine_->upcomingPaths();
        order.insert(order.end(), waiting.begin(), waiting.end());
        suppressHistoryPush_ = true;  // the song we leave is ahead in the order, not behind us
        engine_->playOrder(order);
        return;
    }
    row -= shownHistory_;  // from here on row 0 is the playing track
    if (row <= 0) {
        return;
    }
    const std::vector<std::string> upcoming = engine_->upcomingPaths();
    const std::size_t first = static_cast<std::size_t>(row - 1);
    if (first >= upcoming.size()) {
        return;
    }
    if (!(feeder_->hasContext() && feeder_->shuffle())) {
        // Songs jumped over in an ordered list count as played, so "previous" and the list can reach them.
        pushHistory(currentPath_);
        for (std::size_t i = 0; i < first; ++i) {
            pushHistory(upcoming[i]);
        }
        suppressHistoryPush_ = true;
    }
    if (feeder_->hasContext() && feeder_->shuffle()) {
        // Tracks skipped over were drawn but never heard: give them back to the
        // deck, count the chosen one as heard, and refill behind it.
        feeder_->discardPending();
        feeder_->dropped(upcoming[first]);
        engine_->playOrder({upcoming[first]});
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
        topUp();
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

void PlayerController::describeExternalTrack(const QString& address, const QString& title, const QString& artist,
                                             const QString& album, double durationSeconds) {
    Meta meta;
    meta.title = title;
    meta.artist = artist;
    meta.album = album;
    meta.durationSeconds = durationSeconds;
    metaCache_[toEngine(address)] = std::move(meta);
}

bool PlayerController::wasHeard(const QString& address) const {
    const std::string path = toEngine(address);
    if (path == currentPath_) {
        return true;
    }
    const std::vector<std::string>& heard = history_.entries();
    return std::find(heard.begin(), heard.end(), path) != heard.end();
}

void PlayerController::pushHistory(const std::string& path) {
    if (path.empty()) {
        return;
    }
    if (!history_.entries().empty() && history_.entries().back() == path) {
        return;  // the same song twice in a row is one entry (a restart or a repeat, not a second visit)
    }
    history_.push(path);
}

void PlayerController::markExplicit(const QString& address, bool isExplicit) {
    if (isExplicit) {
        explicitPaths_.insert(toEngine(address));
    } else {
        explicitPaths_.erase(toEngine(address));
    }
}

void PlayerController::setExternalCover(const QString& address, const QString& imageFile) {
    CoverImageProvider::setExternalCover(address, imageFile);
    if (fromEngine(currentPath_) != address) {
        return;
    }
    const QImage cover(imageFile);
    coverUrl_ = cover.isNull() ? QUrl() : QUrl(CoverImageProvider::urlForPath(address));
    updatePalette(cover);
    emit trackChanged();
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
    // What was heard of the song we are leaving (a skip counts for little, a full listen for a lot).
    if (logIndex_ != static_cast<std::size_t>(-1) && duration_ > 1.0) {
        log_.setFraction(logIndex_, position_ / duration_);
        if (!currentPath_.empty() && newPath != currentPath_) {
            emit songLeft(fromEngine(currentPath_), title_, artist_, genre_, std::clamp(position_ / duration_, 0.0, 1.0), bpm_, energy_);
        }
    }
    if (!currentPath_.empty() && !suppressHistoryPush_ && newPath != currentPath_) {
        pushHistory(currentPath_);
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

    // The listening history: this song has started.
    {
        lyric::core::PlayRecord record;
        record.when = QDateTime::currentSecsSinceEpoch();
        record.id = newPath;
        record.title = meta.title.toStdString();
        record.artist = meta.artist.toStdString();
        record.online = newPath.rfind("yt://", 0) == 0;
        record.genre = lyric::core::canonicalGenre(info ? info->genre : std::string());
        if (record.genre.empty()) {
            const auto hint = genreHints_.find(newPath);
            if (hint != genreHints_.end()) record.genre = hint->second;
        }
        genre_ = QString::fromStdString(record.genre);
        mood_.clear();
        logIndex_ = log_.add(std::move(record));
        if (!historyFile_.isEmpty()) saveHistoryTimer_.start();
    }

    feeder_->trackStarted(newPath);  // a shuffled track now counts as heard
    updateDeckSummary();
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
    if (queueShown_ && shownCurrent_ == currentPath_ && upcoming == shownUpcoming_ && shownHistoryTotal_ == history_.size()) {
        return;
    }
    shownHistoryTotal_ = history_.size();
    shownUpcoming_ = upcoming;
    shownCurrent_ = currentPath_;
    queueShown_ = true;

    // The first `ahead` rows are already mixed into the output and can't be edited.
    const std::size_t waiting = engine_->queuedPaths().size();
    const std::size_t ahead = upcoming.size() - std::min(upcoming.size(), waiting);
    std::size_t position = 0;

    QVector<QueueModel::Item> items;
    auto add = [&](const std::string& path, bool current, bool played = false) {
        const Meta& meta = metaFor(path);
        QueueModel::Item item;
        item.title = meta.title;
        item.artist = meta.artist;
        item.durationSeconds = meta.durationSeconds;
        item.cover = QUrl(CoverImageProvider::urlForPath(fromEngine(path)));
        item.current = current;
        item.played = played;
        item.editable = !current && !played && position >= ahead;
        items.push_back(std::move(item));
    };
    // Songs that already played stay in the list, above the playing one.
    const std::vector<std::string>& heard = history_.entries();
    const std::size_t shown = std::min(heard.size(), kShownHistory);
    shownHistory_ = static_cast<int>(shown);
    for (std::size_t i = heard.size() - shown; i < heard.size(); ++i) {
        add(heard[i], false, true);
    }
    if (!currentPath_.empty()) {
        add(currentPath_, true);
    }
    for (const std::string& path : upcoming) {
        add(path, false);
        ++position;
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
            {
                const bool minor = keyName_.contains(QLatin1String("Minor"));
                const lyric::core::Mood m = lyric::core::classifyMood({static_cast<double>(bpm_), energy_ / 10.0,
                                                                       keyName_.isEmpty() ? std::optional<bool>() : std::optional<bool>(minor)});
                mood_ = QString::fromLatin1(lyric::core::moodName(m));
                if (logIndex_ != static_cast<std::size_t>(-1)) log_.setAnalysis(logIndex_, static_cast<double>(bpm_), energy_ / 10.0);
            }
            analysisState_ = QStringLiteral("ready");
            emit analysisChanged();
        }
    } else if (state == State::NotRequested) {
        analysis_->request(currentPath_);
    }
}

} // namespace lyric::ui
