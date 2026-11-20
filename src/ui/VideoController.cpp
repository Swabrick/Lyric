#include "VideoController.hpp"

#include "Lyric/video/MpvPlayer.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUrl>

#include <algorithm>
#include <cmath>

namespace lyric::ui {

namespace {

std::string utf8(const QString& s) {
    const QByteArray b = s.toUtf8();
    return std::string(b.constData(), static_cast<std::size_t>(b.size()));
}

QString fromUtf8(const std::string& s) {
    return QString::fromUtf8(s.c_str(), static_cast<qsizetype>(s.size()));
}

QString baseName(const QString& path) {
    return QFileInfo(path).completeBaseName();
}

QString trackLabel(const lyric::video::VideoTrack& t, int ordinal) {
    QString text = fromUtf8(t.title);
    const QString lang = fromUtf8(t.language);
    if (text.isEmpty() && !lang.isEmpty()) {
        text = lang.toUpper();
    } else if (!lang.isEmpty() && !text.contains(lang, Qt::CaseInsensitive)) {
        text += QStringLiteral(" (") + lang.toUpper() + QLatin1Char(')');
    }
    if (text.isEmpty()) {
        text = QObject::tr("Track %1").arg(ordinal);
    }
    const QString codec = fromUtf8(t.codec);
    if (!codec.isEmpty() && t.type == "audio") {
        text += QStringLiteral(" · ") + codec;
    }
    if (t.external) {
        text += QObject::tr(" (external)");
    }
    return text;
}

QString resolutionBadge(const lyric::video::VideoInfo& info) {
    if (info.width >= 3800 || info.height >= 2000) {
        return QStringLiteral("4K");
    }
    if (info.height >= 1400) {
        return QStringLiteral("1440p");
    }
    if (info.height >= 1000) {
        return QStringLiteral("1080p");
    }
    if (info.height >= 700) {
        return QStringLiteral("720p");
    }
    return info.height > 0 ? QStringLiteral("%1p").arg(info.height) : QString();
}

} // namespace

VideoController::VideoController(std::unique_ptr<lyric::video::IVideoBackend> backend, QObject* parent)
    : QObject(parent),
      backend_(backend ? std::move(backend) : std::make_unique<lyric::video::MpvPlayer>()),
      deck_(std::make_unique<lyric::core::ContextDeck>(":memory:")),
      feeder_(std::make_unique<lyric::core::QueueFeeder>(*deck_)) {
    session_ = std::make_unique<lyric::video::VideoSession>(*backend_, nullptr);
    clock_.start();
    timer_.setInterval(100);
    connect(&timer_, &QTimer::timeout, this, &VideoController::tick);
    timer_.start();
}

VideoController::~VideoController() {
    timer_.stop();
    if (session_) {
        session_->close();
    }
}

std::int64_t VideoController::nowMs() const {
    return clock_.elapsed();
}

bool VideoController::setStateStore(const QString& dbPath) {
    if (active()) {
        return false;
    }
    metaFile_ = QFileInfo(dbPath).absoluteDir().filePath(QStringLiteral("video_meta.json"));
    loadMeta();
    auto store = std::make_unique<lyric::video::PlaybackStateStore>();
    if (!store->open(utf8(dbPath))) {
        return false;
    }
    session_.reset();  // it points at the old store
    store_ = std::move(store);
    session_ = std::make_unique<lyric::video::VideoSession>(*backend_, store_.get());
    refreshContinueWatching();
    return true;
}

bool VideoController::playing() const {
    return active() && backendReady_ && !backend_->isPaused();
}

// ---------------------------------------------------------------- opening

void VideoController::attachSurface(quintptr windowHandle) {
    if (windowHandle == 0 || backendReady_) {
        return;  // the first real window wins; mpv cannot be re-targeted
    }
    surfaceAttached_ = true;
    if (!backend_->initialize(reinterpret_cast<void*>(windowHandle))) {
        error_ = tr("The video player could not start.");
        emit stateChanged();
        return;
    }
    backendReady_ = true;
    backend_->setVolume(volume_ * 100.0);
    startPending();
}

void VideoController::startPending() {
    if (backendReady_ && !pendingPath_.isEmpty()) {
        const QString path = pendingPath_;
        pendingPath_.clear();
        startFile(path);
    }
}

void VideoController::open(const QString& path) {
    openList(QStringLiteral("video:") + path, {path}, 0);
}

void VideoController::openUrl(const QUrl& url) {
    open(url.isLocalFile() ? url.toLocalFile() : url.toString());
}

void VideoController::openList(const QString& contextKey, const QStringList& paths, int startIndex) {
    if (paths.isEmpty()) {
        return;
    }
    std::vector<std::string> list;
    list.reserve(static_cast<std::size_t>(paths.size()));
    for (const QString& p : paths) {
        list.push_back(utf8(p));
    }
    feeder_->setContext(utf8(contextKey), std::move(list), startIndex, feeder_->shuffle());
    const auto first = feeder_->firstTrack();
    if (!first) {
        return;
    }
    history_.clear();
    startFile(fromUtf8(*first));
}

void VideoController::startFile(const QString& path) {
    currentPath_ = path;
    title_ = baseName(path);
    thumb_.clear();
    subtitle_ = subtitleProvider_ ? subtitleProvider_(path) : QString();
    if (const auto it = meta_.constFind(path); it != meta_.constEnd() && !it->title.isEmpty()) {
        // What the feed told us about an online video (its address says nothing: ".../watch").
        title_ = it->title;
        subtitle_ = it->channel;
        thumb_ = it->thumb;
    } else if (path.startsWith(QLatin1String("http"))) {
        title_ = tr("Online video");
    }
    queue_.markPlayed(utf8(path));
    if (subtitle_.isEmpty() && !path.startsWith(QLatin1String("http"))) {
        // Music videos are usually named "Artist - Title".
        const int dash = title_.indexOf(QLatin1String(" - "));
        if (dash > 0 && dash + 3 < title_.size()) {
            subtitle_ = title_.left(dash).trimmed();
            title_ = title_.mid(dash + 3).trimmed();
        }
    }
    error_.clear();
    badges_.clear();
    hwdec_.clear();
    audioTracks_.clear();
    subtitleTracks_.clear();
    position_ = 0.0;
    duration_ = 0.0;
    tickCount_ = 0;
    refreshSuggestions();

    const quint64 serial = ++openSerial_;
    if (!backendReady_) {
        pendingPath_ = path;  // waits for the picture's window
        emit stateChanged();
        return;
    }
    const bool online = path.startsWith(QLatin1String("http")) &&
                        (path.contains(QLatin1String("youtube.com/")) || path.contains(QLatin1String("youtu.be/")));
    if (streamResolver_ && online) {
        // A YouTube address: find the direct streams first (about a second, instant when it was looked up while the
        // pointer rested on the card), rather than leaving it to the player (several seconds).
        emit stateChanged();
        streamResolver_(path, [this, path, serial](bool ok, QString video, QString audio, QString userAgent) {
            if (serial != openSerial_ || currentPath_ != path) {
                return;  // another video was chosen (or this one closed) in the meantime
            }
            launch(path, ok ? video : QString(), audio, userAgent);
        });
        return;
    }
    launch(path, QString(), QString(), QString());
}

void VideoController::launch(const QString& path, const QString& video, const QString& audio, const QString& userAgent) {
    const bool direct = !video.isEmpty();
    if (!(direct ? session_->openStreams(utf8(path), utf8(video), utf8(audio), utf8(userAgent), nowMs())
                 : session_->open(utf8(path), nowMs()))) {
        error_ = tr("Could not open %1").arg(QFileInfo(path).fileName());
        emit message(error_);
        emit stateChanged();
        return;
    }
    backend_->play();
    feeder_->trackStarted(utf8(path));
    overlay_.activity(nowMs());
    overlayVisible_ = true;
    emit overlayChanged();
    emit started(path);
    emit stateChanged();
    emit tracksChanged();
    refreshContinueWatching();
}

void VideoController::close() {
    ++openSerial_;
    pendingPath_.clear();
    if (session_ && session_->active()) {
        session_->close();
    }
    feeder_->clearContext();
    history_.clear();
    currentPath_.clear();
    thumb_.clear();
    title_.clear();
    subtitle_.clear();
    badges_.clear();
    audioTracks_.clear();
    subtitleTracks_.clear();
    position_ = 0.0;
    duration_ = 0.0;
    emit stateChanged();
    emit tracksChanged();
    refreshContinueWatching();
}

// ---------------------------------------------------------------- transport

void VideoController::togglePause() {
    if (active()) {
        backend_->togglePause();
        emit stateChanged();
    }
}

void VideoController::play() {
    if (active()) {
        backend_->play();
        emit stateChanged();
    }
}

void VideoController::pause() {
    if (active()) {
        backend_->pause();
        emit stateChanged();
    }
}

void VideoController::seek(double seconds) {
    if (!active()) {
        return;
    }
    const double limit = duration_ > 0.0 ? duration_ : seconds;
    backend_->seek(std::clamp(seconds, 0.0, limit), /*relative=*/false);
    position_ = std::clamp(seconds, 0.0, limit);
    emit positionChanged();
}

void VideoController::seekBy(double deltaSeconds) {
    if (active()) {
        seek(position_ + deltaSeconds);
    }
}

bool VideoController::hasNext() const {
    if (!active()) {
        return false;
    }
    return !queue_.empty() || feeder_->remainingInOrder() > 0 || (feeder_->shuffle() && feeder_->hasContext()) ||
           feeder_->repeat() != lyric::core::RepeatMode::Off || (nextProvider_ && !nextProvider_(currentPath_).isEmpty()) ||
           (autoplay_ && !suggestionEntries_.empty());
}

void VideoController::next() {
    if (!active()) {
        return;
    }
    const QString target = pickNext(currentPath_);
    if (target.isEmpty()) {
        emit message(tr("This is the last video"));
        return;
    }
    history_.push_back(currentPath_);
    startFile(target);
}

// What plays after `finishedPath`: first what the person queued, then the open playlist (or the next episode), then
// - if autoplay is on - a suggestion from the feed.
QString VideoController::pickNext(const QString& finishedPath) {
    if (const auto queued = queue_.takeNext()) {
        emit queueChanged();
        return fromUtf8(queued->key);
    }
    const auto more = feeder_->take(1, utf8(finishedPath));
    QString target = more.empty() ? QString() : fromUtf8(more[0]);
    if (target.isEmpty() && nextProvider_) {
        target = nextProvider_(finishedPath);
    }
    if (target.isEmpty() && autoplay_) {
        refreshSuggestions();
        if (!suggestionEntries_.empty()) {
            const lyric::core::VideoQueueEntry& s = suggestionEntries_.front();
            target = fromUtf8(s.key);
            rememberMeta(target, VideoMeta{fromUtf8(s.title), fromUtf8(s.subtitle), fromUtf8(s.thumb), s.durationSeconds});
        }
    }
    return target;
}

void VideoController::previous() {
    if (!active()) {
        return;
    }
    if (position_ > 5.0 || history_.empty()) {
        seek(0.0);
        return;
    }
    const QString target = history_.back();
    history_.pop_back();
    startFile(target);
}

void VideoController::setVolume(double v) {
    v = std::clamp(v, 0.0, 1.0);
    if (v == volume_) {
        return;
    }
    volume_ = v;
    if (backendReady_) {
        backend_->setVolume(v * 100.0);
    }
    emit volumeChanged();
}

void VideoController::setShuffle(bool on) {
    if (on == feeder_->shuffle()) {
        return;
    }
    feeder_->setShuffle(on, utf8(currentPath_));
    emit modesChanged();
}

QString VideoController::repeat() const {
    switch (feeder_->repeat()) {
        case lyric::core::RepeatMode::All: return QStringLiteral("all");
        case lyric::core::RepeatMode::One: return QStringLiteral("one");
        case lyric::core::RepeatMode::Off: break;
    }
    return QStringLiteral("off");
}

void VideoController::setRepeat(const QString& mode) {
    using lyric::core::RepeatMode;
    const RepeatMode wanted = mode == QLatin1String("all") ? RepeatMode::All
                              : mode == QLatin1String("one") ? RepeatMode::One : RepeatMode::Off;
    if (wanted == feeder_->repeat()) {
        return;
    }
    feeder_->setRepeat(wanted);
    emit modesChanged();
}

// ---------------------------------------------------------------- tracks

void VideoController::selectAudio(int id) {
    if (active()) {
        session_->selectAudio(id);
        refreshTracks();
    }
}

void VideoController::selectSubtitle(int id) {
    if (active()) {
        session_->selectSubtitle(id);
        refreshTracks();
    }
}

void VideoController::adjustSubtitleDelay(double deltaSeconds) {
    if (active()) {
        session_->adjustSubtitleDelay(deltaSeconds);
        refreshTracks();
        emit message(tr("Subtitle delay %1 s").arg(subtitleDelay_, 0, 'f', 2));
    }
}

void VideoController::resetSubtitleDelay() {
    if (active()) {
        session_->setSubtitleDelay(0.0);
        refreshTracks();
    }
}

void VideoController::refreshTracks() {
    QVariantList audio;
    QVariantList subs;
    bool anySub = false;
    int audioOrdinal = 0;
    int subOrdinal = 0;
    for (const auto& t : backend_->tracks()) {
        QVariantMap row;
        row[QStringLiteral("id")] = t.id;
        row[QStringLiteral("selected")] = t.selected;
        if (t.type == "audio") {
            row[QStringLiteral("label")] = trackLabel(t, ++audioOrdinal);
            audio << row;
        } else if (t.type == "sub") {
            row[QStringLiteral("label")] = trackLabel(t, ++subOrdinal);
            anySub = anySub || t.selected;
            subs << row;
        }
    }
    QVariantMap off;
    off[QStringLiteral("id")] = 0;
    off[QStringLiteral("label")] = tr("Off");
    off[QStringLiteral("selected")] = !anySub;
    subs.prepend(off);

    const double delay = backend_->subtitleDelay();
    if (audio != audioTracks_ || subs != subtitleTracks_ || delay != subtitleDelay_) {
        audioTracks_ = audio;
        subtitleTracks_ = subs;
        subtitleDelay_ = delay;
        emit tracksChanged();
    }
}

void VideoController::refreshInfo() {
    const auto info = backend_->videoInfo();
    QStringList badges;
    const QString res = resolutionBadge(info);
    if (!res.isEmpty()) {
        badges << res;
    }
    if (info.hdr) {
        badges << QStringLiteral("HDR");
    }
    QString hw = fromUtf8(backend_->hwdecCurrent());
    if (hw.isEmpty() || hw == QLatin1String("no")) {
        hw = info.width > 0 ? QStringLiteral("software") : QString();
    }
    if (badges != badges_ || hw != hwdec_) {
        badges_ = badges;
        hwdec_ = hw;
        emit stateChanged();
    }
}

// ---------------------------------------------------------------- on-screen controls

void VideoController::userActivity() {
    overlay_.activity(nowMs());
    if (!overlayVisible_) {
        overlayVisible_ = true;
        emit overlayChanged();
    }
}

void VideoController::setPointerOnControls(bool on) {
    overlay_.setPointerOnControls(on);
}

void VideoController::setMenuOpen(bool open) {
    overlay_.setMenuOpen(open);
    if (open) {
        userActivity();
    }
}

// ---------------------------------------------------------------- timer

void VideoController::tick() {
    if (!backendReady_ || !session_) {
        return;
    }
    if (!session_->active()) {
        return;
    }
    const bool finished = session_->tick(nowMs());
    ++tickCount_;

    if (finished) {
        const QString finishedPath = currentPath_;
        const QString target = pickNext(finishedPath);
        if (!target.isEmpty()) {
            history_.push_back(finishedPath);
            lastStartAutomatic_ = true;   // the screens do not pull the window to the video page for this one
            startFile(target);
            lastStartAutomatic_ = false;
        } else {
            currentPath_.clear();
            position_ = 0.0;
            emit stateChanged();
            refreshContinueWatching();
            emit ended();
        }
        return;
    }

    const double pos = backend_->position();
    const double dur = backend_->duration();
    const bool nowPlaying = playing();
    bool stateDirty = false;
    if (dur != duration_) {
        duration_ = dur;
        stateDirty = true;
    }
    if (nowPlaying != wasPlaying_) {
        wasPlaying_ = nowPlaying;
        stateDirty = true;
    }
    if (pos != position_) {
        position_ = pos;
        emit positionChanged();
    }
    const std::string err = backend_->lastError();
    if (!err.empty() && fromUtf8(err) != error_) {
        error_ = fromUtf8(err);
        stateDirty = true;
        emit message(tr("Playback error: %1").arg(error_));
    }
    if (stateDirty) {
        emit stateChanged();
    }

    if (badges_.isEmpty() || hwdec_.isEmpty() || tickCount_ % 20 == 0) {
        refreshInfo();
    }
    if (tickCount_ % 5 == 1) {
        refreshTracks();
    }

    overlay_.setPaused(backend_->isPaused());
    const bool visible = overlay_.update(nowMs());
    if (visible != overlayVisible_) {
        overlayVisible_ = visible;
        emit overlayChanged();
    }
}

// ---------------------------------------------------------------- continue watching

QVariantMap VideoController::resumeInfo(const QString& path) const {
    QVariantMap map;
    if (!store_) {
        return map;
    }
    const auto state = store_->load(utf8(path));
    if (!state) {
        return map;
    }
    map[QStringLiteral("position")] = state->positionSeconds;
    map[QStringLiteral("duration")] = state->durationSeconds;
    map[QStringLiteral("fraction")] = state->durationSeconds > 0.0 ? std::clamp(state->positionSeconds / state->durationSeconds, 0.0, 1.0) : 0.0;
    return map;
}

// ------------------------------------------------------------------------------------------------ Up next

namespace {

QString durationText(double seconds) {
    if (seconds <= 0.0) return {};
    const long total = std::lround(seconds);
    const long h = total / 3600, m = (total / 60) % 60, s = total % 60;
    return h > 0 ? QStringLiteral("%1:%2:%3").arg(h).arg(m, 2, 10, QLatin1Char('0')).arg(s, 2, 10, QLatin1Char('0'))
                 : QStringLiteral("%1:%2").arg(m).arg(s, 2, 10, QLatin1Char('0'));
}

double parseDurationText(const QString& text) {
    double total = 0.0;
    for (const QString& part : text.split(QLatin1Char(':'))) {
        bool ok = false;
        const int v = part.trimmed().toInt(&ok);
        if (!ok) return 0.0;
        total = total * 60.0 + v;
    }
    return total;
}

}  // namespace

QVariantMap VideoController::mapFromEntry(const lyric::core::VideoQueueEntry& e) {
    QVariantMap m;
    m[QStringLiteral("key")] = fromUtf8(e.key);
    m[QStringLiteral("title")] = fromUtf8(e.title);
    m[QStringLiteral("subtitle")] = fromUtf8(e.subtitle);
    m[QStringLiteral("thumb")] = fromUtf8(e.thumb);
    m[QStringLiteral("duration")] = durationText(e.durationSeconds);
    return m;
}

lyric::core::VideoQueueEntry VideoController::entryFromItem(const QVariantMap& item) {
    lyric::core::VideoQueueEntry e;
    const QString id = item.value(QStringLiteral("videoId")).toString();
    const QString path = item.value(QStringLiteral("path")).toString();
    const QString key = !id.isEmpty() ? QStringLiteral("https://www.youtube.com/watch?v=") + id : path;
    e.key = utf8(key);
    e.title = utf8(item.value(QStringLiteral("title")).toString());
    e.subtitle = utf8(item.value(QStringLiteral("subtitle")).toString());
    e.thumb = utf8(item.value(QStringLiteral("thumb")).toString());
    const QVariant d = item.value(QStringLiteral("duration"));
    e.durationSeconds = d.typeId() == QMetaType::QString ? parseDurationText(d.toString()) : d.toDouble();
    if (e.title.empty() && !key.isEmpty()) {
        e.title = utf8(baseName(key));
    }
    if (!key.isEmpty()) {
        rememberMeta(key, VideoMeta{fromUtf8(e.title), fromUtf8(e.subtitle), fromUtf8(e.thumb), e.durationSeconds});
    }
    return e;
}

QVariantList VideoController::queue() const {
    QVariantList list;
    int index = 0;
    for (const auto& e : queue_.entries()) {
        QVariantMap m = mapFromEntry(e);
        m[QStringLiteral("index")] = index++;
        list << m;
    }
    return list;
}

void VideoController::setAutoplay(bool on) {
    if (on == autoplay_) return;
    autoplay_ = on;
    emit queueChanged();
}

void VideoController::playItem(const QVariantMap& item) {
    const auto e = entryFromItem(item);
    if (e.key.empty()) return;
    open(fromUtf8(e.key));
}

void VideoController::queueItem(const QVariantMap& item) {
    const auto e = entryFromItem(item);
    if (queue_.addToEnd(e)) {
        refreshSuggestions();
        emit queueChanged();
        emit message(tr("Added to Up next"));
    } else if (!e.key.empty()) {
        emit message(tr("Already in Up next"));
    }
}

void VideoController::queueItemNext(const QVariantMap& item) {
    const auto e = entryFromItem(item);
    if (e.key.empty()) return;
    queue_.addNext(e);
    refreshSuggestions();
    emit queueChanged();
    emit message(tr("Playing next"));
}

void VideoController::removeFromQueue(int index) {
    if (index >= 0 && queue_.remove(static_cast<std::size_t>(index))) {
        refreshSuggestions();
        emit queueChanged();
    }
}

void VideoController::moveInQueue(int from, int to) {
    if (from >= 0 && to >= 0 && queue_.move(static_cast<std::size_t>(from), static_cast<std::size_t>(to))) {
        emit queueChanged();
    }
}

void VideoController::clearQueue() {
    if (queue_.empty()) return;
    queue_.clear();
    refreshSuggestions();
    emit queueChanged();
}

void VideoController::playFromQueue(int index) {
    if (index < 0) return;
    const auto e = queue_.takeAt(static_cast<std::size_t>(index));
    if (!e) return;
    emit queueChanged();
    if (active()) history_.push_back(currentPath_);
    startFile(fromUtf8(e->key));
}

void VideoController::playSuggestion(int index) {
    if (index < 0 || static_cast<std::size_t>(index) >= suggestionEntries_.size()) return;
    const auto e = suggestionEntries_[static_cast<std::size_t>(index)];
    rememberMeta(fromUtf8(e.key), VideoMeta{fromUtf8(e.title), fromUtf8(e.subtitle), fromUtf8(e.thumb), e.durationSeconds});
    if (active()) history_.push_back(currentPath_);
    startFile(fromUtf8(e.key));
}

void VideoController::queueSuggestion(int index) {
    if (index < 0 || static_cast<std::size_t>(index) >= suggestionEntries_.size()) return;
    const auto e = suggestionEntries_[static_cast<std::size_t>(index)];
    rememberMeta(fromUtf8(e.key), VideoMeta{fromUtf8(e.title), fromUtf8(e.subtitle), fromUtf8(e.thumb), e.durationSeconds});
    if (queue_.addToEnd(e)) {
        refreshSuggestions();
        emit queueChanged();
    }
}

void VideoController::refreshSuggestions() {
    std::vector<lyric::core::VideoQueueEntry> candidates;
    if (suggestionsProvider_) {
        for (const QVariant& v : suggestionsProvider_()) {
            const QVariantMap item = v.toMap();
            const QString id = item.value(QStringLiteral("videoId")).toString();
            if (id.isEmpty()) continue;
            lyric::core::VideoQueueEntry e;
            e.key = utf8(QStringLiteral("https://www.youtube.com/watch?v=") + id);
            e.title = utf8(item.value(QStringLiteral("title")).toString());
            e.subtitle = utf8(item.value(QStringLiteral("subtitle")).toString());
            e.thumb = utf8(item.value(QStringLiteral("thumb")).toString());
            e.durationSeconds = parseDurationText(item.value(QStringLiteral("duration")).toString());
            candidates.push_back(std::move(e));
        }
    }
    suggestionEntries_ = queue_.suggestions(candidates, utf8(currentPath_), 12);
    QVariantList list;
    for (const auto& e : suggestionEntries_) list << mapFromEntry(e);
    if (list != suggestions_) {
        suggestions_ = list;
        emit queueChanged();
    }
}

void VideoController::rememberMeta(const QString& key, const VideoMeta& meta) {
    if (key.isEmpty() || (meta.title.isEmpty() && meta.thumb.isEmpty())) return;
    const auto it = meta_.constFind(key);
    if (it != meta_.constEnd() && it->title == meta.title && it->channel == meta.channel && it->thumb == meta.thumb) return;
    meta_.insert(key, meta);
    // Keep the saved details of the most recent 300 videos only (a hash has no order: drop arbitrary extras).
    while (meta_.size() > 300) {
        meta_.erase(meta_.begin());
    }
    saveMeta();
}

void VideoController::loadMeta() {
    meta_.clear();
    QFile f(metaFile_);
    if (metaFile_.isEmpty() || !f.open(QIODevice::ReadOnly)) return;
    const QJsonObject root = QJsonDocument::fromJson(f.readAll()).object();
    for (auto it = root.begin(); it != root.end(); ++it) {
        const QJsonObject o = it.value().toObject();
        meta_.insert(it.key(), VideoMeta{o.value(QStringLiteral("title")).toString(), o.value(QStringLiteral("channel")).toString(),
                                         o.value(QStringLiteral("thumb")).toString(), o.value(QStringLiteral("duration")).toDouble()});
    }
}

void VideoController::saveMeta() const {
    if (metaFile_.isEmpty()) return;
    QJsonObject root;
    for (auto it = meta_.constBegin(); it != meta_.constEnd(); ++it) {
        QJsonObject o;
        o.insert(QStringLiteral("title"), it->title);
        o.insert(QStringLiteral("channel"), it->channel);
        o.insert(QStringLiteral("thumb"), it->thumb);
        o.insert(QStringLiteral("duration"), it->durationSeconds);
        root.insert(it.key(), o);
    }
    QFile f(metaFile_);
    if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        f.write(QJsonDocument(root).toJson(QJsonDocument::Compact));
    }
}

void VideoController::refreshContinueWatching() {
    QVariantList list;
    if (store_) {
        const lyric::video::VideoSession::Options options;
        for (const auto& state : store_->recent(24)) {
            const QString path = fromUtf8(state.path);
            const auto saved = meta_.constFind(path);
            const bool online = path.startsWith(QLatin1String("http")) && saved != meta_.constEnd();
            if (!lyric::video::VideoSession::resumePointFor(state, options) || !(online || QFileInfo::exists(path))) {
                continue;
            }
            QVariantMap row;
            row[QStringLiteral("path")] = path;
            row[QStringLiteral("title")] = online ? saved->title : baseName(path);
            row[QStringLiteral("subtitle")] = online ? saved->channel : (subtitleProvider_ ? subtitleProvider_(path) : QString());
            row[QStringLiteral("thumb")] = online ? saved->thumb : QString();
            row[QStringLiteral("position")] = state.positionSeconds;
            row[QStringLiteral("duration")] = state.durationSeconds;
            row[QStringLiteral("fraction")] = state.durationSeconds > 0.0 ? std::clamp(state.positionSeconds / state.durationSeconds, 0.0, 1.0) : 0.0;
            list << row;
            if (list.size() >= 12) {
                break;
            }
        }
    }
    if (list != continueWatching_) {
        continueWatching_ = list;
        emit continueChanged();
    }
}

} // namespace lyric::ui
