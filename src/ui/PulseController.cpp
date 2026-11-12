#include "PulseController.hpp"

#include "PlayerController.hpp"
#include "YtResolver.hpp"

#include <QDateTime>
#include <QDir>
#include <QUuid>

#include "Lyric/core/TasteProfile.hpp"

#include <algorithm>

namespace lyric::ui {

using namespace lyric::core;

namespace {

std::string utf8(const QString& s) { return s.toStdString(); }

std::int64_t nowSeconds() { return QDateTime::currentSecsSinceEpoch(); }

// "Artist • Album • 3:21" / "Channel • 5.5M views" -> the first part.
QString firstSegment(const QString& subtitle) {
    const int bullet = subtitle.indexOf(QChar(0x2022));
    return (bullet >= 0 ? subtitle.left(bullet) : subtitle).trimmed();
}

bool isSongLike(const FeedItem& item) { return !item.videoId.isEmpty(); }

} // namespace

PulseController::PulseController(QObject* parent) : QObject(parent), sessionId_(QUuid::createUuid().toString(QUuid::WithoutBraces)) {
    // The radio asks for a bigger first list than the blueprint's default: the queue should always show 15 waiting.
    config_.radioBatchSize = 20;
}

bool PulseController::open(const QString& directory) {
    QDir().mkpath(directory);
    settings_ = SettingsStore(utf8(QDir(directory).filePath(QStringLiteral("pulse.ini"))));
    settings_.load();
    std::string error;
    if (!store_.open(utf8(QDir(directory).filePath(QStringLiteral("pulse.sqlite3"))), &error)) {
        qWarning().noquote() << "Pulse: could not open its database:" << QString::fromStdString(error);
        return false;
    }
    return true;
}

void PulseController::attach(PlayerController* player) {
    player_ = player;
    if (!player_) return;
    connect(player_, &PlayerController::songLeft, this, &PulseController::onSongLeft);
    connect(player_, &PlayerController::trackStarted, this, &PulseController::onSongStarted);
}

void PulseController::setLearning(bool on) {
    if (on == learning()) return;
    settings_.setBool("learning", on);
    settings_.save();
    emit learningChanged();
}

void PulseController::clearLearning() {
    store_.clearListeningData();
    profilesBuiltForEvents_ = static_cast<std::size_t>(-1);
    recentFeatures_.clear();
    recentIdentities_.clear();
    radio_.queuedIds.clear();
    emit learningChanged();
}

QString PulseController::videoIdOfAddress(const QString& address) { return YtResolver::idFromUri(address); }

QString PulseController::artistOf(const FeedItem& item) { return firstSegment(item.subtitle); }

// ---------------------------------------------------------------- what is known about the listener

std::vector<ListeningEvent> PulseController::allEvents() const {
    // The last half year of kept events, plus the plays the app logged before Pulse existed (so the profile is useful at once).
    const std::int64_t since = nowSeconds() - 183LL * 86400;
    std::vector<ListeningEvent> events = store_.events(since, 6000);
    std::int64_t firstKept = events.empty() ? nowSeconds() + 1 : events.front().timestamp;
    if (player_) {
        std::vector<ListeningEvent> legacy;
        for (const PlayRecord& r : player_->listening().records()) {
            if (r.when >= since && r.when < firstKept) legacy.push_back(eventFromPlay(r));
        }
        events.insert(events.begin(), legacy.begin(), legacy.end());
    }
    return events;
}

void PulseController::refreshProfiles() const {
    const std::size_t count = store_.eventCount();
    if (profilesBuiltForEvents_ == count && nowSeconds() - profilesBuiltAt_ < 120) return;
    const auto events = allEvents();
    longTerm_ = buildLongTermTaste(events, nowSeconds(), config_);
    sessionTaste_ = buildSessionTaste(events, utf8(sessionId_), nowSeconds(), config_);
    profilesBuiltAt_ = nowSeconds();
    profilesBuiltForEvents_ = count;
}

RecommendationContext PulseController::contextFor(const TrackFeatureSet& seed) const {
    refreshProfiles();
    RecommendationContext ctx;
    ctx.seed = seed;
    ctx.longTerm = learning() ? longTerm_ : TasteProfile{};
    ctx.session = learning() ? sessionTaste_ : TasteProfile{};
    ctx.now = nowSeconds();
    ctx.currentYear = QDate::currentDate().year();
    ctx.allowExplicit = player_ ? player_->allowExplicit() : true;
    ctx.config = config_;
    // The artists of what is playing now and of what played lately are known to the listener, whatever the history says.
    for (const std::string& a : seed.artists) ctx.session.heardArtists.insert(a);
    for (const TrackFeatureSet& f : recentFeatures_) {
        ctx.recentSession.push_back(f);
        for (const std::string& a : f.artists) ctx.session.heardArtists.insert(a);
    }
    for (const RecordingIdentity& r : recentIdentities_) ctx.recentIdentities.push_back(r);
    return ctx;
}

RecommendationCandidate PulseController::candidateFor(const FeedItem& item, const QString& origin, double rank) const {
    RecommendationCandidate c;
    const std::int64_t durationMs = parseDurationMs(utf8(item.duration));
    c.identity = makeIdentity({utf8(item.title), utf8(artistOf(item)), "", "", durationMs});
    c.source = {"youtube", utf8(item.videoId)};
    c.features = featuresFromOnline(utf8(item.title), utf8(artistOf(item)), "", durationMs, 0);
    c.origin = utf8(origin);
    c.originRank = rank;
    c.playable = isSongLike(item);
    c.explicitContent = item.explicitContent;
    const auto exposure = store_.exposure(c.identity.canonicalId, nowSeconds() - static_cast<std::int64_t>(config_.exposureWindowHours) * 3600);
    c.exposureCount = exposure.count;
    c.lastExposedAt = exposure.last;
    return c;
}

// ---------------------------------------------------------------- listening events

void PulseController::onSongStarted(const QString& address) {
    const QString id = videoIdOfAddress(address);
    if (id.isEmpty() || !radioActive_) return;
    const auto it = radioItems_.constFind(id);
    if (it != radioItems_.constEnd()) noteRadioPlayed(radio_, it->candidate);
}

void PulseController::onSongLeft(const QString& address, const QString& title, const QString& artist, const QString& genre, double fraction,
                                 double bpm, double energy) {
    if (!learning() || title.isEmpty()) return;
    const std::int64_t durationMs = 0;
    const RecordingIdentity identity = makeIdentity({utf8(title), utf8(artist), "", "", durationMs});
    if (!identity.valid()) return;

    ListeningEvent e;
    e.canonicalTrackId = identity.canonicalId;
    e.sourceId = utf8(address);
    e.timestamp = nowSeconds();
    e.listenedFraction = std::clamp(fraction, 0.0, 1.0);
    e.type = fraction >= 0.85 ? ListeningEventType::Completed : ListeningEventType::Skipped;
    e.artist = identity.normalizedArtist;
    e.genre = utf8(genre);
    e.energy = energy > 0.0 ? energy : -1.0;
    e.bpm = bpm;
    e.sessionId = utf8(sessionId_);
    e.context = "play";
    const QString id = videoIdOfAddress(address);
    if (!id.isEmpty() && radioItems_.contains(id)) {
        const Segment segment = radio_.segmentOf.count(identity.canonicalId) ? radio_.segmentOf.at(identity.canonicalId) : Segment::Close;
        e.context = segment == Segment::Explore ? "radio:explore" : "radio";
        recordRadioFeedback(radio_, identity.canonicalId, e.type, e.listenedFraction);
    }
    e.eventId = e.canonicalTrackId + "@" + std::to_string(e.timestamp) + ":" + eventTypeName(e.type);
    store_.saveRecording(identity, {id.isEmpty() ? "local" : "youtube", id.isEmpty() ? utf8(address) : utf8(id)});
    store_.addEvent(e);

    TrackFeatureSet features = featuresFromOnline(utf8(title), utf8(artist), utf8(genre), durationMs, 0);
    if (energy > 0.0) { features.energy = energy; features.provenance["energy"] = "analysis"; }
    if (bpm > 0.0) { features.bpm = bpm; features.provenance["bpm"] = "analysis"; }
    recentFeatures_.push_back(features);
    recentIdentities_.push_back(identity);
    while (recentFeatures_.size() > 8) recentFeatures_.pop_front();
    while (recentIdentities_.size() > 5) recentIdentities_.pop_front();
}

void PulseController::notInterested(const QVariantMap& item) {
    const QString title = item.value(QStringLiteral("title")).toString();
    const QString artist = firstSegment(item.value(QStringLiteral("subtitle")).toString());
    const RecordingIdentity identity = makeIdentity({utf8(title), utf8(artist), "", "", 0});
    if (!identity.valid()) return;
    ListeningEvent e;
    e.canonicalTrackId = identity.canonicalId;
    e.sourceId = utf8(item.value(QStringLiteral("videoId")).toString());
    e.timestamp = nowSeconds();
    e.type = ListeningEventType::Disliked;
    e.artist = identity.normalizedArtist;
    e.sessionId = utf8(sessionId_);
    e.context = "feedback";
    e.eventId = e.canonicalTrackId + "@" + std::to_string(e.timestamp) + ":disliked";
    store_.saveRecording(identity, {"youtube", e.sourceId});
    store_.addEvent(e);
    profilesBuiltForEvents_ = static_cast<std::size_t>(-1);
    emit learningChanged();
}

void PulseController::liked(const QVariantMap& item) {
    const RecordingIdentity identity = makeIdentity({utf8(item.value(QStringLiteral("title")).toString()), utf8(firstSegment(item.value(QStringLiteral("subtitle")).toString())), "", "", 0});
    if (!identity.valid()) return;
    ListeningEvent e;
    e.canonicalTrackId = identity.canonicalId;
    e.sourceId = utf8(item.value(QStringLiteral("videoId")).toString());
    e.timestamp = nowSeconds();
    e.type = ListeningEventType::Liked;
    e.artist = identity.normalizedArtist;
    e.sessionId = utf8(sessionId_);
    e.context = "feedback";
    e.eventId = e.canonicalTrackId + "@" + std::to_string(e.timestamp) + ":liked";
    store_.addEvent(e);
    profilesBuiltForEvents_ = static_cast<std::size_t>(-1);
    emit learningChanged();
}

// ---------------------------------------------------------------- Song Radio

void PulseController::beginRadio(const FeedItem& seed, const QList<FeedItem>& alreadyQueued) {
    radioActive_ = true;
    radio_ = RadioSession{};
    radio_.id = utf8(QUuid::createUuid().toString(QUuid::WithoutBraces));
    radioSeed_ = seed;
    radioItems_.clear();
    reasons_.clear();
    seedCandidate_ = candidateFor(seed, QStringLiteral("seed"), 1.0);
    radio_.seedCanonicalId = seedCandidate_.identity.canonicalId;
    radioItems_.insert(seed.videoId, {seed, seedCandidate_});
    for (const FeedItem& q : alreadyQueued) {
        if (!isSongLike(q)) continue;
        const RecommendationCandidate c = candidateFor(q, QStringLiteral("queued"), 0.0);
        if (c.identity.valid()) radio_.queuedIds.push_back(c.identity.canonicalId);
        radioItems_.insert(q.videoId, {q, c});
    }
}

QList<FeedItem> PulseController::chooseRadio(const QList<FeedItem>& items, int count) {
    QList<FeedItem> chosen;
    if (!radioActive_ || count <= 0) return chosen;

    // Candidates: one per recording (an upload of something already offered is a duplicate, not a second song).
    DuplicateIndex index(config_);
    std::vector<RecommendationCandidate> candidates;
    std::vector<FeedItem> sources;
    const int total = static_cast<int>(items.size());
    for (int i = 0; i < total; ++i) {
        const FeedItem& item = items[i];
        if (!isSongLike(item)) continue;
        RecommendationCandidate c = candidateFor(item, QStringLiteral("radio"), 1.0 - static_cast<double>(i) / std::max(1, total));
        const auto r = index.resolve(c.identity, c.source);
        if (r.merged) continue;                       // the same recording as one already in the pool
        c.identity.canonicalId = r.canonicalId;
        candidates.push_back(std::move(c));
        sources.push_back(item);
    }
    if (candidates.empty()) return chosen;

    // Seed features (artist known, genre when the title says it) and the listener.
    TrackFeatureSet seed = seedCandidate_.features;
    RecommendationContext ctx = contextFor(seed);
    ctx.seedIdentity = seedCandidate_.identity;

    const auto batch = planRadioBatch(radio_, candidates, ctx, static_cast<std::size_t>(count));
    commitRadioBatch(radio_, candidates, batch);
    for (const RadioPick& pick : batch) {
        const FeedItem& item = sources[pick.candidate];
        chosen << item;
        radioItems_.insert(item.videoId, {item, candidates[pick.candidate]});
        reasons_[item.videoId] = [&] {
            QStringList r;
            r << QString::fromLatin1(segmentName(pick.segment));
            for (const std::string& reason : pick.score.reasons) r << QString::fromStdString(reason);
            return r;
        }();
        store_.saveRecording(candidates[pick.candidate].identity, candidates[pick.candidate].source);
        store_.addExposure(candidates[pick.candidate].identity.canonicalId, "radio", nowSeconds());
    }
    return chosen;
}

QStringList PulseController::reasonsFor(const QString& videoId) const { return reasons_.value(videoId); }

// ---------------------------------------------------------------- Discover

void PulseController::dedupeSections(QList<FeedSection>& sections) const {
    DuplicateIndex index(config_);
    for (FeedSection& section : sections) {
        QList<FeedItem> kept;
        for (const FeedItem& item : section.items) {
            if (!isSongLike(item) || (item.kind != QLatin1String("song") && item.kind != QLatin1String("video"))) {
                kept << item;                          // albums, playlists, artists, mixes are not recordings
                continue;
            }
            const IdentityInput in{utf8(item.title), utf8(artistOf(item)), "", "", parseDurationMs(utf8(item.duration))};
            const RecordingIdentity id = makeIdentity(in);
            const auto r = index.resolve(id, {"youtube", utf8(item.videoId)});
            if (r.merged) continue;                    // another upload of a recording already shown
            kept << item;
        }
        section.items = kept;
    }
}

QVariantList PulseController::dedupeShelves(const QVariantList& shelves) const {
    refreshProfiles();
    DuplicateIndex index(config_);
    QVariantList out;
    for (const QVariant& shelfValue : shelves) {
        QVariantMap shelf = shelfValue.toMap();
        QVariantList kept;
        for (const QVariant& cardValue : shelf.value(QStringLiteral("items")).toList()) {
            const QVariantMap card = cardValue.toMap();
            const QString kind = card.value(QStringLiteral("kind")).toString();
            const QString videoId = card.value(QStringLiteral("videoId")).toString();
            if (videoId.isEmpty() || (kind != QLatin1String("song") && kind != QLatin1String("video"))) {
                kept << card;                          // albums, playlists, artists, mixes are not recordings
                continue;
            }
            const RecordingIdentity id = makeIdentity({utf8(card.value(QStringLiteral("title")).toString()),
                                                       utf8(firstSegment(card.value(QStringLiteral("subtitle")).toString())), "", "",
                                                       parseDurationMs(utf8(card.value(QStringLiteral("duration")).toString()))});
            if (learning() && longTerm_.dislikes(id.normalizedArtist)) continue;      // an artist the listener turned away from
            if (index.resolve(id, {"youtube", utf8(videoId)}).merged) continue;
            kept << card;
        }
        if (kept.isEmpty() && !shelf.value(QStringLiteral("items")).toList().isEmpty()) continue;   // everything on it was a repeat
        shelf[QStringLiteral("items")] = kept;
        out << shelf;
    }
    return out;
}

void PulseController::noteShown(const QList<FeedItem>& items, const QString& surface) {
    if (!learning()) return;
    const std::int64_t now = nowSeconds();
    for (const FeedItem& item : items) {
        if (!isSongLike(item)) continue;
        const RecordingIdentity id = makeIdentity({utf8(item.title), utf8(artistOf(item)), "", "", parseDurationMs(utf8(item.duration))});
        if (id.valid()) store_.addExposure(id.canonicalId, utf8(surface), now);
    }
}

} // namespace lyric::ui
