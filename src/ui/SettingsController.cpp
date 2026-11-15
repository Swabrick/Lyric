#include "SettingsController.hpp"

#include "PlayerController.hpp"

#include "Lyric/core/AudioEngine.hpp"

#include <QVector>

#include <algorithm>

namespace lyric::ui {

namespace {

struct Preset {
    const char* name;
    double gains[10];
};

// 31 Hz, 62, 125, 250, 500, 1 k, 2 k, 4 k, 8 k, 16 k
constexpr Preset kPresets[] = {
    {"Flat", {0, 0, 0, 0, 0, 0, 0, 0, 0, 0}},
    {"Bass Boost", {6, 5, 4, 2, 0, 0, 0, 0, 0, 0}},
    {"Treble Boost", {0, 0, 0, 0, 0, 0, 2, 4, 5, 6}},
    {"Vocal", {-2, -2, -1, 1, 3, 4, 3, 1, 0, -1}},
    {"Rock", {5, 4, 2, -1, -2, -1, 2, 4, 5, 5}},
    {"Electronic", {5, 4, 1, 0, -2, 2, 1, 3, 4, 5}},
    {"Acoustic", {4, 4, 3, 1, 1, 1, 2, 3, 3, 2}},
};

constexpr double kMaxGainDb = 12.0;

std::string toUtf8(const QString& s) {
    const QByteArray b = s.toUtf8();
    return std::string(b.constData(), static_cast<std::size_t>(b.size()));
}

QString fromUtf8(const std::string& s) {
    return QString::fromUtf8(s.c_str(), static_cast<qsizetype>(s.size()));
}

} // namespace

SettingsController::SettingsController(PlayerController* player, const QString& filePath, QObject* parent)
    : QObject(parent), player_(player), store_(toUtf8(filePath)) {
    saveTimer_.setSingleShot(true);
    saveTimer_.setInterval(400);
    connect(&saveTimer_, &QTimer::timeout, this, &SettingsController::saveNow);

    store_.load();
    loadAll();
    applyAll();

    // What the last song change was, for the Transitions section (a cheap once-a-second look).
    transitionPoll_.setInterval(1000);
    connect(&transitionPoll_, &QTimer::timeout, this, &SettingsController::pollTransition);
    transitionPoll_.start();

    if (player_) {
        // Remember the player's own modes and volume as they change.
        connect(player_, &PlayerController::shuffleChanged, this, [this] {
            store_.setBool("play.shuffle", player_->shuffle());
            scheduleSave();
        });
        connect(player_, &PlayerController::repeatChanged, this, [this] {
            store_.setString("play.repeat", toUtf8(player_->repeat()));
            scheduleSave();
        });
        connect(player_, &PlayerController::autoplayChanged, this, [this] {
            store_.setBool("play.autoplay", player_->autoplay());
            scheduleSave();
        });
        connect(player_, &PlayerController::volumeChanged, this, [this] {
            store_.setDouble("play.volume", player_->volume());
            scheduleSave();
        });
    }
}

SettingsController::~SettingsController() {
    saveNow();
}

void SettingsController::loadAll() {
    eqEnabled_ = store_.getBool("eq.enabled", true);
    for (int i = 0; i < 10; ++i) {
        eqDb_[i] = std::clamp(store_.getDouble("eq.band" + std::to_string(i), 0.0), -kMaxGainDb, kMaxGainDb);
    }
    eqPreset_ = fromUtf8(store_.getString("eq.preset", "Flat"));
    const QString feed = fromUtf8(store_.getString("audio.crossfeed", "off"));
    crossfeed_ = (feed == "weak" || feed == "normal" || feed == "strong") ? feed : QStringLiteral("off");
    // New installs start in Smart mode with transition intelligence on; an explicit choice is kept as it was.
    transitionMode_ = store_.getString("transition.mode", "smart") == "smart" ? QStringLiteral("smart") : QStringLiteral("simple");
    transitionIntelligence_ = fromUtf8(lyric::core::transitionIntelligenceName(
        lyric::core::parseTransitionIntelligence(store_.getString("transition.intelligence", "balanced").c_str())));
    transitionLength_ = fromUtf8(lyric::core::transitionLengthName(
        lyric::core::parseTransitionLength(store_.getString("transition.length", "balanced").c_str())));
    transitionStyle_ = fromUtf8(lyric::core::transitionStylePreferenceName(
        lyric::core::parseTransitionStylePreference(store_.getString("transition.style", "auto").c_str())));
    vocalProtection_ = store_.getBool("transition.vocalprotection", true);
    crossfadeSeconds_ = std::clamp(store_.getDouble("transition.seconds", 3.0), 0.0, 12.0);
    loudnessMatching_ = store_.getBool("loudness.enabled", true);
    targetLufs_ = std::clamp(store_.getDouble("loudness.target", -16.0), -30.0, -8.0);
    beatSync_ = store_.getBool("transition.beatsync", true);
    tempoSync_ = store_.getBool("transition.temposync", true);
    loopingVisuals_ = store_.getBool("content.loopingVisuals", true);
    allowExplicit_ = store_.getBool("content.allowExplicit", true);
    showUnplayable_ = store_.getBool("content.showUnplayable", false);
    gapless_ = store_.getBool("playback.gapless", true);
    monoAudio_ = store_.getBool("playback.mono", false);
    broadcastStatus_ = store_.getBool("playback.broadcastStatus", true);
    idleSeconds_ = std::clamp(store_.getDouble("ui.idleSeconds", 20.0), 0.0, 600.0);
    windowMaterial_ = fromUtf8(store_.getString("ui.windowMaterial", "solid"));
    profileName_ = fromUtf8(store_.getString("profile.name", ""));
    lastPage_ = fromUtf8(store_.getString("ui.lastPage", ""));
    profilePicture_ = QUrl(fromUtf8(store_.getString("profile.picture", "")));
}

void SettingsController::applyAll() {
    if (!player_) {
        return;
    }
    applyEq();
    applyTransitions();
    player_->engine().setGaplessEnabled(gapless_);
    player_->engine().setMonoOutput(monoAudio_);
    player_->setAllowExplicit(allowExplicit_);
    player_->engine().setBs2bEnabled(crossfeed_ != QLatin1String("off"));
    using Preset = lyric::core::BS2B::Preset;
    player_->engine().setBs2bPreset(crossfeed_ == QLatin1String("weak") ? Preset::Weak
                                    : crossfeed_ == QLatin1String("strong") ? Preset::Strong : Preset::Normal);

    player_->setShuffle(store_.getBool("play.shuffle", false));
    player_->setRepeat(fromUtf8(store_.getString("play.repeat", "off")));
    player_->setAutoplay(store_.getBool("play.autoplay", false));
    player_->setVolume(std::clamp(store_.getDouble("play.volume", 1.0), 0.0, 1.0));
}

void SettingsController::applyEq() {
    if (!player_) {
        return;
    }
    for (int i = 0; i < 10; ++i) {
        player_->engine().setEqBandGain(i, eqEnabled_ ? eqDb_[i] : 0.0);
    }
}

void SettingsController::applyTransitions() {
    if (!player_) {
        return;
    }
    auto& engine = player_->engine();
    engine.setCrossfadeDuration(crossfadeSeconds_);
    engine.setTransitionMode(transitionMode_ == QLatin1String("smart") ? lyric::core::TransitionMode::Smart
                                                                      : lyric::core::TransitionMode::SimpleCrossfade);
    lyric::core::TransitionOptions options;
    // Loudness balance now lives in the engine for EVERY transition mode (Sound > Listening level), so the older
    // Smart-only matching stays off: it would apply a second, different gain.
    options.matchLoudness = false;
    options.targetLoudnessLufs = targetLufs_;
    options.beatSync = beatSync_;
    options.tempoSync = tempoSync_;
    options.intelligence = lyric::core::parseTransitionIntelligence(toUtf8(transitionIntelligence_).c_str());
    options.length = lyric::core::parseTransitionLength(toUtf8(transitionLength_).c_str());
    options.stylePreference = lyric::core::parseTransitionStylePreference(toUtf8(transitionStyle_).c_str());
    options.vocalProtection = vocalProtection_;
    engine.setTransitionOptions(options);
}

void SettingsController::setTransitionIntelligence(const QString& v) {
    const QString clean = fromUtf8(lyric::core::transitionIntelligenceName(lyric::core::parseTransitionIntelligence(toUtf8(v).c_str())));
    if (clean == transitionIntelligence_) return;
    transitionIntelligence_ = clean;
    store_.setString("transition.intelligence", toUtf8(clean));
    applyTransitions();
    scheduleSave();
    emit changed();
}

void SettingsController::setTransitionLength(const QString& v) {
    const QString clean = fromUtf8(lyric::core::transitionLengthName(lyric::core::parseTransitionLength(toUtf8(v).c_str())));
    if (clean == transitionLength_) return;
    transitionLength_ = clean;
    store_.setString("transition.length", toUtf8(clean));
    applyTransitions();
    scheduleSave();
    emit changed();
}

void SettingsController::setTransitionStyle(const QString& v) {
    const QString clean = fromUtf8(lyric::core::transitionStylePreferenceName(lyric::core::parseTransitionStylePreference(toUtf8(v).c_str())));
    if (clean == transitionStyle_) return;
    transitionStyle_ = clean;
    store_.setString("transition.style", toUtf8(clean));
    applyTransitions();
    scheduleSave();
    emit changed();
}

void SettingsController::setVocalProtection(bool on) {
    if (on == vocalProtection_) return;
    vocalProtection_ = on;
    store_.setBool("transition.vocalprotection", on);
    applyTransitions();
    scheduleSave();
    emit changed();
}

void SettingsController::pollTransition() {
    if (!player_) {
        return;
    }
    const lyric::core::TransitionReport r = player_->engine().lastTransition();
    if (!r.valid || r.sequence == lastTransitionSequence_) {
        return;
    }
    lastTransitionSequence_ = r.sequence;
    lastTransition_ = fromUtf8(r.label);
    lastTransitionDetail_ = fromUtf8(r.summary);
    emit lastTransitionChanged();
}

void SettingsController::scheduleSave() {
    saveTimer_.start();
}

void SettingsController::saveNow() {
    saveTimer_.stop();
    if (store_.dirty()) {
        store_.save();
    }
}

// ---------------------------------------------------------------- equalizer

QVariantList SettingsController::eqGains() const {
    QVariantList list;
    for (double db : eqDb_) {
        list << db;
    }
    return list;
}

QStringList SettingsController::eqBandLabels() const {
    return {"31", "62", "125", "250", "500", "1k", "2k", "4k", "8k", "16k"};
}

QStringList SettingsController::eqPresetNames() const {
    QStringList names;
    for (const Preset& p : kPresets) {
        names << QString::fromLatin1(p.name);
    }
    return names;
}

QVector<double> SettingsController::presetGains(const QString& name) {
    for (const Preset& p : kPresets) {
        if (name == QLatin1String(p.name)) {
            return QVector<double>(std::begin(p.gains), std::end(p.gains));
        }
    }
    return {};
}

void SettingsController::setEqEnabled(bool on) {
    if (on == eqEnabled_) {
        return;
    }
    eqEnabled_ = on;
    store_.setBool("eq.enabled", on);
    applyEq();
    scheduleSave();
    emit changed();
}

void SettingsController::setEqGain(int band, double db) {
    if (band < 0 || band >= 10) {
        return;
    }
    db = std::clamp(db, -kMaxGainDb, kMaxGainDb);
    eqDb_[band] = db;
    store_.setDouble("eq.band" + std::to_string(band), db);
    eqPreset_ = QStringLiteral("Custom");
    store_.setString("eq.preset", "Custom");
    if (!eqEnabled_) {
        eqEnabled_ = true;  // touching a slider means "I want to hear this"
        store_.setBool("eq.enabled", true);
        applyEq();
    } else if (player_) {
        player_->engine().setEqBandGain(band, db);
    }
    scheduleSave();
    emit changed();
}

void SettingsController::applyEqPreset(const QString& name) {
    const QVector<double> gains = presetGains(name);
    if (gains.size() != 10) {
        return;
    }
    for (int i = 0; i < 10; ++i) {
        eqDb_[i] = gains[i];
        store_.setDouble("eq.band" + std::to_string(i), gains[i]);
    }
    eqPreset_ = name;
    store_.setString("eq.preset", toUtf8(name));
    eqEnabled_ = true;
    store_.setBool("eq.enabled", true);
    applyEq();
    scheduleSave();
    emit changed();
}

// ---------------------------------------------------------------- audio

void SettingsController::setCrossfeed(const QString& mode) {
    const QString clean = (mode == "weak" || mode == "normal" || mode == "strong") ? mode : QStringLiteral("off");
    if (clean == crossfeed_) {
        return;
    }
    crossfeed_ = clean;
    store_.setString("audio.crossfeed", toUtf8(clean));
    if (player_) {
        using Preset = lyric::core::BS2B::Preset;
        player_->engine().setBs2bPreset(clean == "weak" ? Preset::Weak : clean == "strong" ? Preset::Strong : Preset::Normal);
        player_->engine().setBs2bEnabled(clean != "off");
    }
    scheduleSave();
    emit changed();
}

void SettingsController::setTransitionMode(const QString& mode) {
    const QString clean = mode == QLatin1String("smart") ? QStringLiteral("smart") : QStringLiteral("simple");
    if (clean == transitionMode_) {
        return;
    }
    transitionMode_ = clean;
    store_.setString("transition.mode", toUtf8(clean));
    applyTransitions();
    scheduleSave();
    emit changed();
}

void SettingsController::setCrossfadeSeconds(double seconds) {
    seconds = std::clamp(seconds, 0.0, 12.0);
    if (seconds == crossfadeSeconds_) {
        return;
    }
    crossfadeSeconds_ = seconds;
    store_.setDouble("transition.seconds", seconds);
    applyTransitions();
    scheduleSave();
    emit changed();
}

void SettingsController::setLoudnessMatching(bool on) {
    if (on == loudnessMatching_) {
        return;
    }
    loudnessMatching_ = on;
    store_.setBool("loudness.enabled", on);
    applyTransitions();
    scheduleSave();
    emit changed();
}

void SettingsController::setTargetLufs(double lufs) {
    lufs = std::clamp(lufs, -30.0, -8.0);
    if (lufs == targetLufs_) {
        return;
    }
    targetLufs_ = lufs;
    store_.setDouble("loudness.target", lufs);
    applyTransitions();
    scheduleSave();
    emit changed();
}

void SettingsController::setTempoSync(bool on) {
    if (on == tempoSync_) {
        return;
    }
    tempoSync_ = on;
    store_.setBool("transition.temposync", on);
    applyTransitions();
    scheduleSave();
    emit changed();
}

void SettingsController::setBeatSync(bool on) {
    if (on == beatSync_) {
        return;
    }
    beatSync_ = on;
    store_.setBool("transition.beatsync", on);
    applyTransitions();
    scheduleSave();
    emit changed();
}

// ---------------------------------------------------------------- content and playback

#define LYRIC_BOOL_SETTING(Name, member, key, apply)    \
    void SettingsController::set##Name(bool on) {        \
        if (on == member) {                              \
            return;                                      \
        }                                                \
        member = on;                                     \
        store_.setBool(key, on);                         \
        apply;                                           \
        scheduleSave();                                  \
        emit changed();                                  \
    }

LYRIC_BOOL_SETTING(LoopingVisuals, loopingVisuals_, "content.loopingVisuals", (void)0)
LYRIC_BOOL_SETTING(AllowExplicit, allowExplicit_, "content.allowExplicit", if (player_) player_->setAllowExplicit(on))
LYRIC_BOOL_SETTING(ShowUnplayable, showUnplayable_, "content.showUnplayable", (void)0)
LYRIC_BOOL_SETTING(Gapless, gapless_, "playback.gapless", if (player_) player_->engine().setGaplessEnabled(on))
LYRIC_BOOL_SETTING(MonoAudio, monoAudio_, "playback.mono", if (player_) player_->engine().setMonoOutput(on))
LYRIC_BOOL_SETTING(BroadcastStatus, broadcastStatus_, "playback.broadcastStatus", (void)0)

#undef LYRIC_BOOL_SETTING

// ---------------------------------------------------------------- interface

void SettingsController::setIdleSeconds(double seconds) {
    seconds = std::clamp(seconds, 0.0, 600.0);
    if (seconds == idleSeconds_) {
        return;
    }
    idleSeconds_ = seconds;
    store_.setDouble("ui.idleSeconds", seconds);
    scheduleSave();
    emit changed();
}

void SettingsController::setLastPage(const QString& page) {
    // Only the main screens are worth coming back to (not Settings, Now Playing or a video).
    static const QStringList kReturnable = {QStringLiteral("discover"), QStringLiteral("home"), QStringLiteral("library"), QStringLiteral("playlists")};
    if (page == lastPage_ || !kReturnable.contains(page)) {
        return;
    }
    lastPage_ = page;
    store_.setString("ui.lastPage", page.toStdString());
    scheduleSave();
    emit lastPageChanged();
}

void SettingsController::setWindowMaterial(const QString& material) {
    const QString clean = (material == QLatin1String("mica") || material == QLatin1String("acrylic")) ? material : QStringLiteral("solid");
    if (clean == windowMaterial_) {
        return;
    }
    windowMaterial_ = clean;
    store_.setString("ui.windowMaterial", toUtf8(clean));
    scheduleSave();
    emit changed();
}

void SettingsController::setProfileName(const QString& name) {
    const QString clean = name.trimmed();
    if (clean == profileName_) {
        return;
    }
    profileName_ = clean;
    store_.setString("profile.name", toUtf8(clean));
    scheduleSave();
    emit changed();
}

void SettingsController::setProfilePicture(const QUrl& url) {
    if (url == profilePicture_) {
        return;
    }
    profilePicture_ = url;
    store_.setString("profile.picture", toUtf8(url.toString()));
    scheduleSave();
    emit changed();
}

} // namespace lyric::ui
