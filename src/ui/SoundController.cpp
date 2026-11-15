#include "SoundController.hpp"

#include "PlayerController.hpp"

#include "Lyric/core/AudioDecoder.hpp"
#include "Lyric/core/AudioEngine.hpp"

#include <QClipboard>
#include <QCoreApplication>
#include <QFileInfo>
#include <QGuiApplication>
#include <QMetaObject>
#include <QStringList>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <thread>

namespace lyric::ui {

namespace {

constexpr int kCurvePoints = 40;

QString num(double v, int decimals = 1) {
    return QString::number(v, 'f', decimals);
}

std::string albumKeyOf(const std::string& path) {
    if (path.empty() || core::AudioDecoder::isRemote(path)) {
        return {};  // a stream has no album folder: it is balanced on its own
    }
    // Songs of one album live in one folder.
    return std::filesystem::path(path).parent_path().string();
}

QVariantMap routeMap(const core::AudioRouteInfo& r) {
    QVariantMap m;
    m.insert(QStringLiteral("open"), r.open);
    m.insert(QStringLiteral("lost"), r.lost);
    m.insert(QStringLiteral("deviceId"), QString::fromStdString(r.deviceId));
    m.insert(QStringLiteral("deviceName"), QString::fromStdString(r.deviceName));
    m.insert(QStringLiteral("backend"), QString::fromStdString(r.backend));
    m.insert(QStringLiteral("shareMode"), QString::fromStdString(r.shareMode));
    m.insert(QStringLiteral("format"), QString::fromStdString(r.format));
    m.insert(QStringLiteral("sampleRate"), r.sampleRate);
    m.insert(QStringLiteral("channels"), r.channels);
    m.insert(QStringLiteral("requestedSampleRate"), r.requestedSampleRate);
    m.insert(QStringLiteral("requestedChannels"), r.requestedChannels);
    m.insert(QStringLiteral("converting"), r.converting);
    m.insert(QStringLiteral("bufferMs"), r.bufferMs);
    m.insert(QStringLiteral("underruns"), static_cast<qulonglong>(r.underruns));
    m.insert(QStringLiteral("lastError"), QString::fromStdString(r.lastError));
    return m;
}

QString formatText(int rate, int channels) {
    return QString::fromStdString(core::AudioDeviceManager::describeFormat(rate, channels));
}

}  // namespace

SoundController::SoundController(PlayerController* player, const QString& settingsFile, const QString& loudnessFile,
                                 QObject* parent)
    : QObject(parent), player_(player), store_(settingsFile.toStdString()), loudnessCache_(std::make_shared<core::LoudnessCache>()) {
    saveTimer_.setSingleShot(true);
    saveTimer_.setInterval(400);
    connect(&saveTimer_, &QTimer::timeout, this, &SoundController::saveNow);

    loudnessCache_->setStoreFile(loudnessFile.toStdString());
    store_.load();
    load();
    rebuildBassCurve();
    applyAll();

    pollTimer_.setInterval(1500);
    connect(&pollTimer_, &QTimer::timeout, this, &SoundController::poll);
    pollTimer_.start();
    poll();  // fills the status maps, so the screens never see an empty one
}

SoundController::~SoundController() {
    saveNow();
    pollTimer_.stop();
    // Worker threads (listing / switching devices) use the engine: let them finish before it goes away.
    for (int i = 0; i < 400 && workers_.load() > 0; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
}

void SoundController::load() {
    deviceId_ = store_.getString("output.device", "");
    autoFallback_ = store_.getBool("output.autoFallback", true);

    level_.mode = core::parseLoudnessMode(store_.getString("level.mode", "balanced"));
    level_.customTargetLufs = std::clamp(store_.getDouble("level.target", -16.0), -30.0, -8.0);
    level_.customMaxBoostDb = std::clamp(store_.getDouble("level.maxBoost", 6.0), 0.0, 12.0);
    level_.customMaxCutDb = std::clamp(store_.getDouble("level.maxCut", 12.0), 0.0, 24.0);
    level_.ceilingDbtp = std::clamp(store_.getDouble("level.ceiling", -1.0), -6.0, -0.1);
    level_.albumMode = store_.getBool("level.album", false);
    autoHeadroom_ = store_.getBool("headroom.auto", true);

    bass_.enabled = store_.getBool("bass.enabled", false);
    bass_.character = store_.getString("bass.character", "balanced");
    bass_.intensity = store_.getDouble("bass.intensity", 0.5);
    bass_.focus = store_.getDouble("bass.focus", 0.0);
    bass_.punch = store_.getDouble("bass.punch", 0.0);
    bass_.deep = store_.getDouble("bass.deep", 0.0);
    bass_.sub = store_.getDouble("bass.sub", 0.0);
    bass_.subsonicProtection = store_.getBool("bass.subsonic", true);
    bass_ = core::sanitize(bass_);
}

void SoundController::applyAll() {
    if (!player_) {
        return;
    }
    auto& engine = player_->engine();
    engine.setLoudnessCache(loudnessCache_);
    engine.setAlbumKeyResolver(albumKeyOf);
    applyLevel();
    applyBass();
    if (!deviceId_.empty()) {
        engine.setOutputDevice(deviceId_);  // nothing is open yet: only remembered, opened at the first play
    }
}

void SoundController::applyLevel() {
    if (!player_) {
        return;
    }
    player_->engine().setLoudnessSettings(level_);
    player_->engine().setAutoHeadroom(autoHeadroom_);
}

void SoundController::applyBass() {
    if (!player_) {
        return;
    }
    player_->engine().setBass(bass_);
    player_->engine().setBassCompareOff(bassCompareOff_ && bass_.enabled);
    rebuildBassCurve();
}

void SoundController::scheduleSave() {
    saveTimer_.start();
}

void SoundController::saveNow() {
    store_.setString("output.device", deviceId_);
    store_.setBool("output.autoFallback", autoFallback_);
    store_.setString("level.mode", core::loudnessModeName(level_.mode));
    store_.setDouble("level.target", level_.customTargetLufs);
    store_.setDouble("level.maxBoost", level_.customMaxBoostDb);
    store_.setDouble("level.maxCut", level_.customMaxCutDb);
    store_.setDouble("level.ceiling", level_.ceilingDbtp);
    store_.setBool("level.album", level_.albumMode);
    store_.setBool("headroom.auto", autoHeadroom_);
    store_.setBool("bass.enabled", bass_.enabled);
    store_.setString("bass.character", bass_.character);
    store_.setDouble("bass.intensity", bass_.intensity);
    store_.setDouble("bass.focus", bass_.focus);
    store_.setDouble("bass.punch", bass_.punch);
    store_.setDouble("bass.deep", bass_.deep);
    store_.setDouble("bass.sub", bass_.sub);
    store_.setBool("bass.subsonic", bass_.subsonicProtection);
    store_.setInt("bass.profileVersion", core::kBassProfileVersion);
    store_.save();
}

void SoundController::setNotice(const QString& text) {
    if (notice_ == text) {
        return;
    }
    notice_ = text;
    emit noticeChanged();
}

void SoundController::addBusy(int delta) {
    const bool before = busy();
    busy_ += delta;
    if (before != busy()) {
        emit busyChanged();
    }
}

// ---------------------------------------------------------------------------------------------- output

QString SoundController::routeSummary() const {
    if (route_.value(QStringLiteral("open")).toBool()) {
        const QString share = route_.value(QStringLiteral("shareMode")).toString();
        QString text = route_.value(QStringLiteral("deviceName")).toString() + QStringLiteral(" \u00B7 ") +
                       formatText(route_.value(QStringLiteral("sampleRate")).toInt(), route_.value(QStringLiteral("channels")).toInt()) +
                       QStringLiteral(" \u00B7 ") + route_.value(QStringLiteral("backend")).toString();
        if (share == QLatin1String("shared") || share == QLatin1String("exclusive")) {
            text += QLatin1Char(' ') + share;
        }
        return text;
    }
    return deviceId_.empty() ? tr("The system default output is used when playback starts")
                             : tr("Your chosen output is used when playback starts");
}

void SoundController::setAutoFallback(bool on) {
    if (on == autoFallback_) {
        return;
    }
    autoFallback_ = on;
    scheduleSave();
    emit routeChanged();
}

void SoundController::adoptListing(const core::AudioDeviceManager::Listing& listing) {
    const std::string openId = route_.value(QStringLiteral("deviceId")).toString().toStdString();
    const bool open = route_.value(QStringLiteral("open")).toBool();
    QVariantList list;
    bool preferredPresent = deviceId_.empty();
    for (const core::AudioDeviceInfo& d : listing.devices) {
        QVariantMap m;
        m.insert(QStringLiteral("id"), QString::fromStdString(d.id));
        m.insert(QStringLiteral("name"), QString::fromStdString(d.name));
        m.insert(QStringLiteral("isDefault"), d.isDefault);
        m.insert(QStringLiteral("backend"), QString::fromStdString(d.backend));
        QStringList rates;
        for (int r : d.sampleRates) rates << (r % 1000 == 0 ? QString::number(r / 1000) : QString::number(r / 1000.0, 'f', 1));
        m.insert(QStringLiteral("rates"), rates.isEmpty() ? QString() : rates.join(QStringLiteral(" \u00B7 ")) + QStringLiteral(" kHz"));
        QStringList formats;
        for (const std::string& f : d.formats) formats << QString::fromStdString(f);
        m.insert(QStringLiteral("formats"), formats.join(QStringLiteral(", ")));
        m.insert(QStringLiteral("selected"), !deviceId_.empty() && d.id == deviceId_);
        m.insert(QStringLiteral("active"), open && (openId.empty() ? d.isDefault : d.id == openId));
        list << m;
        if (d.id == deviceId_) preferredPresent = true;
    }
    devices_ = list;
    deviceKnownMissing_ = !preferredPresent;
    preferredAvailableAgain_ = !deviceId_.empty() && preferredPresent && open && openId != deviceId_;
    emit devicesChanged();
    emit routeChanged();
}

void SoundController::refreshDevices() {
    if (!player_) {
        return;
    }
    const quint64 generation = ++listGeneration_;
    addBusy(+1);
    ++workers_;
    QPointer<SoundController> self(this);
    std::atomic<int>* workers = &workers_;
    std::thread([self, generation, workers]() {
        auto listing = core::AudioDeviceManager::listPlaybackDevices(true, false);
        workers->fetch_sub(1);  // (the controller waits for this before it is destroyed)
        QMetaObject::invokeMethod(QCoreApplication::instance(), [self, generation, listing = std::move(listing)]() {
            if (!self) return;
            if (generation == self->listGeneration_) {
                if (!listing.error.empty()) {
                    self->setNotice(QString::fromStdString(listing.error));
                } else {
                    self->adoptListing(listing);
                }
            }
            self->addBusy(-1);
        }, Qt::QueuedConnection);
    }).detach();
}

void SoundController::selectDevice(const QString& id) {
    if (!player_) {
        return;
    }
    const std::string wanted = id.toStdString();
    addBusy(+1);
    ++workers_;
    QPointer<SoundController> self(this);
    PlayerController* player = player_;
    std::atomic<int>* workers = &workers_;
    std::thread([self, player, wanted, workers]() {
        const bool ok = player->engine().setOutputDevice(wanted);
        workers->fetch_sub(1);
        QMetaObject::invokeMethod(QCoreApplication::instance(), [self, wanted, ok]() {
            if (!self) return;
            if (ok) {
                self->deviceId_ = wanted;
                self->preferredAvailableAgain_ = false;
                self->scheduleSave();
                self->setNotice(QString());
                self->updateRoute();
                self->refreshDevices();
            } else {
                const QString why = QString::fromStdString(self->player_->engine().outputRoute().lastError);
                self->setNotice(why.isEmpty() ? self->tr("That output could not be used. Your previous output is still playing.") : why);
            }
            self->addBusy(-1);
        }, Qt::QueuedConnection);
    }).detach();
}

void SoundController::switchBackToPreferred() {
    if (!deviceId_.empty()) {
        selectDevice(QString::fromStdString(deviceId_));
    }
}

void SoundController::updateRoute() {
    if (!player_) {
        return;
    }
    route_ = routeMap(player_->engine().outputRoute());
    emit routeChanged();
}

// ---------------------------------------------------------------------------------------------- level

QVariantMap SoundController::levelPreset(const QString& mode) const {
    core::LoudnessSettings s = level_;
    s.mode = core::parseLoudnessMode(mode.toStdString());
    const core::ResolvedLoudness r = core::resolveLoudness(s);
    QVariantMap m;
    m.insert(QStringLiteral("target"), r.targetLufs);
    m.insert(QStringLiteral("boost"), r.maxBoostDb);
    m.insert(QStringLiteral("cut"), r.maxCutDb);
    m.insert(QStringLiteral("ceiling"), r.ceilingDbtp);
    return m;
}

void SoundController::setLevelMode(const QString& mode) {
    const auto parsed = core::parseLoudnessMode(mode.toStdString());
    if (parsed == level_.mode) return;
    level_.mode = parsed;
    applyLevel();
    scheduleSave();
    emit levelChanged();
}

void SoundController::setLevelTarget(double v) {
    v = std::clamp(v, -30.0, -8.0);
    if (v == level_.customTargetLufs) return;
    level_.customTargetLufs = v;
    applyLevel();
    scheduleSave();
    emit levelChanged();
}

void SoundController::setLevelMaxBoost(double v) {
    v = std::clamp(v, 0.0, 12.0);
    if (v == level_.customMaxBoostDb) return;
    level_.customMaxBoostDb = v;
    applyLevel();
    scheduleSave();
    emit levelChanged();
}

void SoundController::setLevelMaxCut(double v) {
    v = std::clamp(v, 0.0, 24.0);
    if (v == level_.customMaxCutDb) return;
    level_.customMaxCutDb = v;
    applyLevel();
    scheduleSave();
    emit levelChanged();
}

void SoundController::setLevelCeiling(double v) {
    v = std::clamp(v, -6.0, -0.1);
    if (v == level_.ceilingDbtp) return;
    level_.ceilingDbtp = v;
    applyLevel();
    scheduleSave();
    emit levelChanged();
}

void SoundController::setLevelAlbum(bool on) {
    if (on == level_.albumMode) return;
    level_.albumMode = on;
    applyLevel();
    scheduleSave();
    emit levelChanged();
}

void SoundController::setAutoHeadroom(bool on) {
    if (on == autoHeadroom_) return;
    autoHeadroom_ = on;
    applyLevel();
    scheduleSave();
    emit levelChanged();
}

// ---------------------------------------------------------------------------------------------- bass

QVariantList SoundController::bassCharacters() const {
    QVariantList list;
    for (const auto& c : core::bassCharacters()) {
        QVariantMap m;
        m.insert(QStringLiteral("id"), QString::fromUtf8(c.id.data(), static_cast<qsizetype>(c.id.size())));
        m.insert(QStringLiteral("name"), QString::fromUtf8(c.name.data(), static_cast<qsizetype>(c.name.size())));
        m.insert(QStringLiteral("summary"), QString::fromUtf8(c.summary.data(), static_cast<qsizetype>(c.summary.size())));
        list << m;
    }
    return list;
}

QVariantList SoundController::bassCurveFrequencies() const {
    QVariantList list;
    for (int i = 0; i < kCurvePoints; ++i) {
        list << 20.0 * std::pow(2000.0 / 20.0, static_cast<double>(i) / (kCurvePoints - 1));
    }
    return list;
}

void SoundController::rebuildBassCurve() {
    const core::BassTargets t = core::designBass(bass_, 48000.0);
    bassCurve_.clear();
    for (int i = 0; i < kCurvePoints; ++i) {
        const double hz = 20.0 * std::pow(2000.0 / 20.0, static_cast<double>(i) / (kCurvePoints - 1));
        bassCurve_ << (t.active ? core::bassResponseDb(t, 48000.0, hz) : 0.0);
    }
    bassMaxBoostDb_ = t.active ? t.maxBoostDb : 0.0;
}

#define LYRIC_BASS_SETTER(NAME, FIELD, EXPR)            \
    void SoundController::NAME {                         \
        const auto before = bass_;                       \
        EXPR;                                            \
        bass_ = core::sanitize(bass_);                   \
        if (bass_ == before) return;                     \
        applyBass();                                     \
        scheduleSave();                                  \
        emit bassChanged();                              \
    }

LYRIC_BASS_SETTER(setBassEnabled(bool on), enabled, bass_.enabled = on)
LYRIC_BASS_SETTER(setBassCharacter(const QString& id), character, bass_.character = id.toStdString())
LYRIC_BASS_SETTER(setBassIntensity(double v), intensity, bass_.intensity = v)
LYRIC_BASS_SETTER(setBassFocus(double v), focus, bass_.focus = v)
LYRIC_BASS_SETTER(setBassPunch(double v), punch, bass_.punch = v)
LYRIC_BASS_SETTER(setBassDeep(double v), deep, bass_.deep = v)
LYRIC_BASS_SETTER(setBassSub(double v), sub, bass_.sub = v)
LYRIC_BASS_SETTER(setBassSubsonic(bool on), subsonicProtection, bass_.subsonicProtection = on)

#undef LYRIC_BASS_SETTER

void SoundController::setBassCompareOff(bool off) {
    if (off == bassCompareOff_) return;
    bassCompareOff_ = off;
    applyBass();
    emit bassChanged();
}

void SoundController::resetBass() {
    const bool enabled = bass_.enabled;
    bass_ = core::BassSettings{};
    bass_.enabled = enabled;
    bassCompareOff_ = false;
    applyBass();
    scheduleSave();
    emit bassChanged();
}

// ---------------------------------------------------------------------------------------------- polling

void SoundController::setWatching(bool on) {
    if (on == watching_) return;
    watching_ = on;
    pollTimer_.setInterval(on ? 250 : 1500);
    if (on) {
        poll();
    }
    emit watchingChanged();
}

void SoundController::poll() {
    if (!player_) {
        return;
    }
    core::EngineTelemetry t = player_->engine().telemetry();

    // The route, and a device that went away: fall back to the system default instead of staying silent.
    const QVariantMap newRoute = routeMap(t.route);
    if (newRoute != route_) {
        route_ = newRoute;
        emit routeChanged();
    }
    if (t.route.lost) {
        if (autoFallback_ && fallbackAttempts_ < 3) {
            ++fallbackAttempts_;
            const bool wasChosen = !t.route.deviceId.empty();
            setNotice(wasChosen ? tr("Your output device was disconnected. Switched to the system default.")
                                : tr("The output device stopped. Trying to reconnect."));
            ++workers_;
            addBusy(+1);
            QPointer<SoundController> self(this);
            PlayerController* player = player_;
            std::atomic<int>* workers = &workers_;
            std::thread([self, player, workers]() {
                player->engine().setOutputDevice("");
                workers->fetch_sub(1);
                QMetaObject::invokeMethod(QCoreApplication::instance(), [self]() {
                    if (!self) return;
                    self->updateRoute();
                    self->refreshDevices();
                    self->addBusy(-1);
                }, Qt::QueuedConnection);
            }).detach();
        }
    } else {
        fallbackAttempts_ = 0;
    }

    // Loudness status for the Listening level screen.
    const core::LoudnessStatus& ls = t.loudness;
    QVariantMap level;
    level.insert(QStringLiteral("active"), ls.active);
    level.insert(QStringLiteral("measured"), ls.measured);
    level.insert(QStringLiteral("pending"), ls.pending);
    level.insert(QStringLiteral("song"), QFileInfo(QString::fromStdString(ls.path)).completeBaseName());
    level.insert(QStringLiteral("integratedLufs"), ls.integratedLufs);
    level.insert(QStringLiteral("loudnessRangeLu"), ls.loudnessRangeLu);
    level.insert(QStringLiteral("truePeakDbtp"), ls.truePeakDbtp);
    level.insert(QStringLiteral("targetLufs"), ls.targetLufs);
    level.insert(QStringLiteral("wantedDb"), ls.wantedDb);
    level.insert(QStringLiteral("appliedDb"), ls.appliedDb);
    level.insert(QStringLiteral("limit"), QString::fromUtf8(core::gainLimitName(ls.limit)));
    level.insert(QStringLiteral("albumApplied"), ls.albumApplied);
    level.insert(QStringLiteral("hasSong"), !ls.path.empty());
    levelStatus_ = level;

    if (watching_) {
        QVariantMap d;
        d.insert(QStringLiteral("deviceName"), QString::fromStdString(t.route.deviceName));
        d.insert(QStringLiteral("backend"), QString::fromStdString(t.route.backend));
        d.insert(QStringLiteral("shareMode"), QString::fromStdString(t.route.shareMode));
        d.insert(QStringLiteral("routeOpen"), t.route.open);
        d.insert(QStringLiteral("engineFormat"), t.route.open ? formatText(t.route.requestedSampleRate, t.route.requestedChannels) : QString());
        d.insert(QStringLiteral("deviceFormat"), t.route.open ? formatText(t.route.sampleRate, t.route.channels) : QString());
        d.insert(QStringLiteral("deviceSampleFormat"), QString::fromStdString(t.route.format));
        d.insert(QStringLiteral("converting"), t.route.converting);
        d.insert(QStringLiteral("deviceBufferMs"), t.deviceBufferMs);
        d.insert(QStringLiteral("queueMs"), t.outputQueueMs);
        d.insert(QStringLiteral("latencyMs"), t.estimatedLatencyMs);
        d.insert(QStringLiteral("deviceUnderruns"), static_cast<qulonglong>(t.route.underruns));
        d.insert(QStringLiteral("engineStarvations"), static_cast<qulonglong>(t.engineStarvations));
        d.insert(QStringLiteral("limiterReductionDb"), t.dsp.limiterReductionDb);
        d.insert(QStringLiteral("maxLimiterReductionDb"), t.dsp.maxLimiterReductionDb);
        d.insert(QStringLiteral("outputPeakDbfs"), t.dsp.outputPeakDbfs);
        d.insert(QStringLiteral("ceilingDb"), t.dsp.limiterCeilingDb);
        d.insert(QStringLiteral("limitedFrames"), static_cast<qulonglong>(t.dsp.limitedFrames));
        d.insert(QStringLiteral("guardActivations"), static_cast<qulonglong>(t.dsp.guardActivations));
        d.insert(QStringLiteral("preampDb"), t.dsp.preampDb);
        d.insert(QStringLiteral("eqBoostDb"), t.dsp.eqBoostDb);
        d.insert(QStringLiteral("bassBoostDb"), t.dsp.bassBoostDb);
        d.insert(QStringLiteral("totalBoostDb"), t.dsp.totalBoostDb);
        d.insert(QStringLiteral("eqActive"), t.dsp.eqActive);
        d.insert(QStringLiteral("bassActive"), t.dsp.bassActive);
        d.insert(QStringLiteral("crossfeedActive"), t.dsp.crossfeedActive);
        d.insert(QStringLiteral("lastError"), QString::fromStdString(t.route.lastError));
        d.insert(QStringLiteral("transitionLabel"), QString::fromStdString(t.transition.label));
        d.insert(QStringLiteral("transitionSummary"), QString::fromStdString(t.transition.summary));
        d.insert(QStringLiteral("transitionPlanned"), t.transition.planned);
        d.insert(QStringLiteral("transitionVocalSafe"), t.transition.vocalSafe);
        d.insert(QStringLiteral("transitionBeatLocked"), t.transition.beatLocked);
        diagnostics_ = d;
    }
    emit telemetryChanged();
}

QString SoundController::diagnosticsReport() const {
    const QVariantMap& d = diagnostics_;
    const QVariantMap& l = levelStatus_;
    QStringList lines;
    lines << QStringLiteral("Lyric sound diagnostics");
    lines << QStringLiteral("Output: %1 (%2 %3)").arg(d.value(QStringLiteral("deviceName")).toString(), d.value(QStringLiteral("backend")).toString(), d.value(QStringLiteral("shareMode")).toString());
    lines << QStringLiteral("Engine format: %1").arg(d.value(QStringLiteral("engineFormat")).toString());
    lines << QStringLiteral("Device format: %1 (%2)%3").arg(d.value(QStringLiteral("deviceFormat")).toString(), d.value(QStringLiteral("deviceSampleFormat")).toString(),
                                                          d.value(QStringLiteral("converting")).toBool() ? QStringLiteral(", converted by the audio layer") : QString());
    lines << QStringLiteral("Buffers: queue %1 ms, device %2 ms, estimated control-to-sound latency %3 ms")
                 .arg(d.value(QStringLiteral("queueMs")).toInt()).arg(num(d.value(QStringLiteral("deviceBufferMs")).toDouble()), num(d.value(QStringLiteral("latencyMs")).toDouble(), 0));
    lines << QStringLiteral("Underruns: device %1, engine %2").arg(d.value(QStringLiteral("deviceUnderruns")).toULongLong()).arg(d.value(QStringLiteral("engineStarvations")).toULongLong());
    lines << QStringLiteral("Limiter: ceiling %1 dB, reduction now %2 dB, deepest %3 dB, output peak %4 dBFS, guard hits %5")
                 .arg(num(d.value(QStringLiteral("ceilingDb")).toDouble()), num(d.value(QStringLiteral("limiterReductionDb")).toDouble()),
                      num(d.value(QStringLiteral("maxLimiterReductionDb")).toDouble()), num(d.value(QStringLiteral("outputPeakDbfs")).toDouble()))
                 .arg(d.value(QStringLiteral("guardActivations")).toULongLong());
    lines << QStringLiteral("Headroom: preamp %1 dB for boosts of EQ %2 dB, bass %3 dB, together %4 dB")
                 .arg(num(d.value(QStringLiteral("preampDb")).toDouble()), num(d.value(QStringLiteral("eqBoostDb")).toDouble()),
                      num(d.value(QStringLiteral("bassBoostDb")).toDouble()), num(d.value(QStringLiteral("totalBoostDb")).toDouble()));
    lines << QStringLiteral("Listening level: %1, song %2 LUFS, target %3 LUFS, applied %4 dB (%5)")
                 .arg(levelMode(), num(l.value(QStringLiteral("integratedLufs")).toDouble()), num(l.value(QStringLiteral("targetLufs")).toDouble()),
                      num(l.value(QStringLiteral("appliedDb")).toDouble()), l.value(QStringLiteral("limit")).toString());
    lines << QStringLiteral("Last transition: %1 (%2)").arg(d.value(QStringLiteral("transitionLabel")).toString(), d.value(QStringLiteral("transitionSummary")).toString());
    lines << QStringLiteral("Bass: %1, character %2, intensity %3%").arg(bass_.enabled ? QStringLiteral("on") : QStringLiteral("off"), bassCharacter()).arg(qRound(bass_.intensity * 100));
    return lines.join(QLatin1Char('\n'));
}

void SoundController::copyDiagnostics() const {
    if (auto* cb = QGuiApplication::clipboard()) {
        cb->setText(diagnosticsReport());
    }
}

}  // namespace lyric::ui
