#pragma once

#include "Lyric/core/BS2B.hpp"
#include "Lyric/core/BassProcessor.hpp"
#include "Lyric/core/LoudnessNormalizer.hpp"
#include "Lyric/core/PlaybackDsp.hpp"
#include "Lyric/core/TrackLoudness.hpp"
#include "Lyric/core/Crossfader.hpp"
#include "Lyric/core/Equalizer.hpp"
#include "Lyric/core/IAudioSink.hpp"
#include "Lyric/core/RingBuffer.hpp"
#include "Lyric/core/SkipRegions.hpp"
#include "Lyric/core/TrackAnalysisCache.hpp"
#include "Lyric/core/TransitionPlanner.hpp"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <optional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace lyric::core {

class LoadedPlugin;  // PluginLoader.hpp

/// What the loudness balance did to the song that is playing (for the Listening Level page and diagnostics).
struct LoudnessStatus {
    std::string path;
    bool active = false;          ///< Track Loudness Balance is on
    bool measured = false;        ///< the song's loudness is known
    bool pending = false;         ///< being measured right now (a provisional gain of 0 dB is applied)
    double integratedLufs = 0.0;
    double loudnessRangeLu = 0.0;
    double truePeakDbtp = -120.0;
    double targetLufs = -16.0;
    double wantedDb = 0.0;        ///< the gain that reaches the target
    double appliedDb = 0.0;       ///< the gain applied after boost/cut limits and peak safety
    GainLimit limit = GainLimit::NoMeasurement;
    bool albumApplied = false;    ///< album mode kept this song's level relative to its album
};

/// What the last song change did and why (for a few words on the screen and the diagnostics).
struct TransitionReport {
    bool valid = false;
    bool planned = false;         ///< from the intelligent planner (false: a plain or fallback fade)
    std::string label;            ///< "Vocal-safe handoff \u00B7 3.0 s"
    std::string summary;          ///< the reason, in a sentence
    std::string style;            ///< the style name
    double seconds = 0.0;
    bool vocalSafe = false;
    bool beatLocked = false;
    bool correlationAware = false;
    bool bassHandover = false;
    std::uint64_t sequence = 0;   ///< counts song changes, so a screen can tell a new one from the same one
};

/// Everything the diagnostics page shows about the sound path.
struct EngineTelemetry {
    DspTelemetry dsp;
    AudioRouteInfo route;
    std::uint64_t engineStarvations = 0;  ///< times the engine thread failed to keep the output queue fed
    int outputQueueMs = 150;              ///< how far ahead of the speakers the engine mixes (control latency)
    double deviceBufferMs = 0.0;
    double estimatedLatencyMs = 0.0;      ///< control action -> sound: queue + device buffer + limiter lookahead
    LoudnessStatus loudness;
    TransitionReport transition;
};

/// How AudioEngine moves from one queued track to the next.
enum class TransitionMode {
    /// Fixed-length equal-power crossfade that ends exactly when the
    /// outgoing track does. No analysis, no waiting; the original behaviour.
    SimpleCrossfade,

    /// Each track is analysed in the background (loudness, tempo, key) and
    /// every boundary is planned by TransitionPlanner: tracks are brought to
    /// the same loudness, and when the tempos match the fade is a whole
    /// number of beats that starts on a beat of the outgoing track, with the
    /// incoming track entering on its first beat. If analysis isn't
    /// available in time the engine falls back to SimpleCrossfade for that
    /// boundary. The FIRST track of a run waits for its own analysis (about
    /// a second or two) before playback starts, so its loudness is right
    /// from the first note.
    Smart,
};

/// A consistent picture of what the listener is hearing RIGHT NOW, for the UI.
///
/// The engine decodes and mixes several seconds ahead of the speakers, so
/// "what the engine just produced" is not "what is playing". Every field
/// here is worked out from what has actually left the output buffer, so the
/// track title changes when the new track becomes audible and the position
/// matches the sound (including while paused, when it stands still).
struct TransportSnapshot {
    enum class State {
        Idle,      ///< not started, or stopped
        Playing,
        Paused,
        Finished,  ///< the queue ran out and everything queued has been heard
    };

    State state = State::Idle;

    /// Path of the audible track; empty before the first track is heard.
    std::string trackPath;

    /// Changes every time a DIFFERENT track becomes audible (never for a
    /// seek within a track); 0 means "no track yet". Compare it with the
    /// previous snapshot's value to detect a track change.
    std::uint64_t trackSerial = 0;

    double positionSeconds = 0.0;
    double durationSeconds = 0.0;  ///< 0 when the container doesn't say
    float volume = 1.0f;
};

/// Plays a queue of audio files back to back through the full Module 1
/// pipeline: FFmpeg decode -> loudness gain -> equal-power crossfade blend
/// -> Equalizer -> BS2B crossfeed -> output.
///
/// During a transition the next track decodes concurrently on its own
/// thread, and the overlap is a real blend of the outgoing track's tail and
/// the incoming track's head - not a hard cut. EQ and BS2B run once, on the
/// already-blended signal, so only one thread ever touches the shared
/// filter state.
///
/// KNOWN LIMITATION: all queued tracks are expected to share the sample
/// rate/channel count passed to prepare() - there's no per-track
/// resampling or channel remapping yet.
class AudioEngine {
public:
    /// Plays through the default sound device.
    AudioEngine();

    /// Plays through a custom sink (used by tests).
    explicit AudioEngine(std::unique_ptr<IAudioSink> sink);

    ~AudioEngine();

    AudioEngine(const AudioEngine&) = delete;
    AudioEngine& operator=(const AudioEngine&) = delete;

    /// Must be called once before start(). Configures the DSP chain and
    /// output device for this sample rate/channel count. Fails (returns
    /// false) if called while already running.
    bool prepare(double sampleRate, int channelCount);

    /// Adds a track to the end of the playback queue. Safe to call before
    /// or during playback.
    void enqueue(const std::string& path);

    /// Removes every not-yet-started track from the queue. Does not
    /// affect whatever is currently playing or already-started crossfade.
    void clearQueue();

    // ---- Queue editing (only the not-yet-started queue; see upcomingPaths()) ----

    /// Removes the queued track at `index` (0 = the first track still waiting
    /// in queuedPaths()). Tracks the engine has already mixed in ahead of the
    /// speakers cannot be edited. Returns false if `index` is out of range.
    bool removeQueued(std::size_t index);

    /// Moves the queued track at `from` so it ends up at index `to` (both
    /// indices into queuedPaths()). Returns false if either is out of range.
    bool moveQueued(std::size_t from, std::size_t to);

    /// Inserts `path` into the waiting queue at `index` (clamped to the end);
    /// index 0 makes it the next track that has not yet been mixed.
    void insertQueued(std::size_t index, const std::string& path);

    /// Starts playback: opens the output device and begins working
    /// through the queue on a dedicated engine thread. Returns false if
    /// prepare() hasn't been called yet, or the output device fails to
    /// open.
    bool start();

    /// Stops playback as soon as possible - does not wait for in-flight
    /// decoding to finish, thanks to AudioDecoder's cancellation hook -
    /// and closes the output device. Safe to call even if start() was
    /// never called.
    void stop();

    /// True from start() until the last queued track has been HEARD to its end
    /// (or stop()). Note this outlasts decoding: the engine works a few
    /// seconds ahead of the speakers, and keeps servicing seek/skip/playNow
    /// while that last stretch plays out.
    bool isRunning() const;

    /// How many seconds of overlap to blend between consecutive tracks.
    /// Defaults to 3.0s. In Smart mode this is the PREFERRED length - the
    /// planner may adjust it to fit the beat grid or shorten it for
    /// clashing keys. Changing this mid-playback only affects the NEXT
    /// transition, not one already in progress.
    void setCrossfadeDuration(double seconds);

    /// Chooses how transitions are made. Defaults to SimpleCrossfade.
    /// Takes effect from the next track that starts.
    void setTransitionMode(TransitionMode mode);

    /// Tunes Smart mode (target loudness, tempo tolerance, ...). The
    /// preferredCrossfadeSeconds field is ignored: use setCrossfadeDuration().
    void setTransitionOptions(const TransitionOptions& options);

    /// Lets the caller supply the cache Smart mode uses for track analysis.
    /// Pre-analysing tracks into a cache before (or while) playing makes
    /// their plans available instantly, and the same cache can be shared
    /// with a UI that wants to show BPM/key/loudness. Without this the
    /// engine creates a private cache for each run. Takes effect at the
    /// next start().
    void setAnalysisCache(std::shared_ptr<TrackAnalysisCache> cache);

    /// Receives short human-readable lines about what the engine decided
    /// ("Plan: 8B -> 9B ..."). Called on the engine thread; keep it quick.
    void setTransitionLogger(std::function<void(const std::string&)> logger);

    /// Lets the engine leave out the stretches of songs that are not music (spoken intros, sponsor reads,
    /// end cards). The registry says, per song path, which stretches those are, on the song's own timeline.
    /// A song that starts with such a stretch is entered after it, one that ends with one is faded out
    /// where the music ends, and one in the middle is jumped over. Smart transitions are planned on what
    /// is left, so the fade-out begins at the last music and the next song's beat sync starts at ITS first
    /// music: a removed stretch is never part of a transition. Without a registry (the default) nothing is
    /// skipped. Takes effect from the next track that starts; stretches that arrive late for the song
    /// already playing are honoured as long as playback has not reached them.
    void setSkipRegistry(std::shared_ptr<SkipRegistry> registry);

    /// DEVELOPMENT AID until real seeking exists (Module 5): the first
    /// track of the next start() begins this many seconds in, so a
    /// transition can be heard without sitting through a whole song. The
    /// skipped audio is decoded and discarded, which is very fast.
    void setFirstTrackStartOffset(double seconds);

    // ---- Transport (all safe to call from any thread, e.g. the UI) ----

    /// Pauses/resumes within one device buffer. Position and visualizer
    /// data freeze while paused.
    void pause();
    void resume();
    bool isPaused() const;

    /// Linear gain 0..1 (clamped); applied at the sound device, so it is
    /// instant and survives across tracks. Pick any perceptual curve in the UI.
    void setVolume(float linearGain);
    float volume() const;

    /// Jumps within the AUDIBLE track (which, because the engine works ahead
    /// of the speakers, may not be the one currently being decoded). Any
    /// later tracks already mixed into the output are put back in the queue.
    /// Asynchronous: returns true if the request was accepted (engine
    /// running). The target is clamped to the track. Works while paused and
    /// during a crossfade (the fade is abandoned and the track restarts at
    /// the target).
    bool seek(double seconds);

    /// Ends the audible track now (no fade) and moves to the next one - which
    /// may already have been mixed in ahead; it is restarted from its
    /// beginning. If nothing is next, playback finishes. Resumes if paused.
    /// Returns false if the engine isn't running.
    bool skipToNext();

    /// Plays `path` immediately, then carries on with the queue. If the
    /// engine isn't running it is started. Resumes if paused. Used for
    /// click-to-play and "previous".
    bool playNow(const std::string& path);

    /// Replaces EVERYTHING that would play (the queue and any tracks already
    /// mixed in ahead of the speakers) with `order`, and starts `order[0]`
    /// immediately, with no fade; `order[1..]` become the new queue. Resumes
    /// if paused and starts the engine if it isn't running. An empty `order`
    /// stops playback. This is the one primitive behind "click a track in the
    /// queue", "previous track" and "play these files now".
    bool playOrder(const std::vector<std::string>& order);

    /// What is audible now. Cheap enough to poll every frame (~60 Hz).
    TransportSnapshot snapshot() const;

    /// Tracks still waiting in the queue, in play order. This does NOT include
    /// tracks the engine has already mixed into the output ahead of what is
    /// audible - for the "Up Next" list use upcomingPaths().
    std::vector<std::string> queuedPaths() const;

    /// Everything that will play after the audible track, in order: tracks
    /// already mixed in ahead of the speakers, then the queue. This is what
    /// the user thinks of as "up next".
    std::vector<std::string> upcomingPaths() const;

    /// Copies the last `frames` frames of what is AUDIBLE (post-EQ, mono mix)
    /// into `mono`, oldest first, zero-padded at the front if playback has
    /// not yet produced that much. For the spectrum analyzer: it reads
    /// from the same moment as the speakers, not seconds ahead of them.
    /// `frames` should be at most 16384. Returns the number of real frames.
    std::size_t copyRecentAudio(float* mono, std::size_t frames) const;

    // ---- DSP controls ----
    // Safe to call from the UI thread at any time (e.g. while dragging a
    // slider): the new value is stored atomically and picked up by the engine
    // thread, which is the only thread that touches the filters.

    /// Gain of EQ band 0..9 in dB (out-of-range bands are ignored).
    void setEqBandGain(int bandIndex, double gainDb);
    void setBs2bPreset(BS2B::Preset preset);
    /// Audio-filter plugins that process every sample after the built-in DSP, in order.
    /// Replaces the previous set (an empty list removes them all). Safe to call at any time:
    /// instances are created here and handed to the engine thread. Needs prepare() first.
    void setPluginFilters(const std::vector<std::shared_ptr<LoadedPlugin>>& plugins);

    /// Headphone crossfeed on/off (stereo only). On by default.
    void setBs2bEnabled(bool enabled);
    bool bs2bEnabled() const { return bs2bEnabled_.load(std::memory_order_relaxed); }

    /// Mono audio: every channel is replaced by the average of all channels (for one-sided hearing,
    /// a single speaker, or a mono headset). Off by default. Safe to call at any time.
    void setMonoOutput(bool enabled) {
        monoOutput_.store(enabled, std::memory_order_relaxed);
        dsp_.setMono(enabled);
    }
    bool monoOutput() const { return monoOutput_.load(std::memory_order_relaxed); }

    /// Gapless playback (on by default): one song follows the previous one with no pause. When off, and
    /// the crossfade is 0, a short pause is left between songs (kTrackGapSeconds) like a CD player would.
    /// With a crossfade the songs overlap either way. Safe to call at any time.
    void setGaplessEnabled(bool enabled) { gapless_.store(enabled, std::memory_order_relaxed); }
    bool gaplessEnabled() const { return gapless_.load(std::memory_order_relaxed); }
    static constexpr double kTrackGapSeconds = 0.6;

    // ---- Sound upgrade: loudness balance, bass, headroom, limiter, output device ----
    // All safe from any thread; audible changes glide (nothing clicks) and are heard within the output queue
    // length (see setOutputQueueMs) - not seconds later.

    /// Track Loudness Balance. The library default is Off; the application sets Balanced.
    void setLoudnessSettings(const LoudnessSettings& settings);
    LoudnessSettings loudnessSettings() const;
    /// Where measurements come from / are remembered (shared with the application so they persist).
    void setLoudnessCache(std::shared_ptr<LoudnessCache> cache);
    /// Album mode: which album a song belongs to ("" = unknown: that song is balanced on its own).
    void setAlbumKeyResolver(std::function<std::string(const std::string&)> resolver);

    void setBass(const BassSettings& settings) { dsp_.setBass(settings); }
    /// A/B: hear the bass processing off (loudness-matched) or on.
    void setBassCompareOff(bool off) { dsp_.setBassCompareOff(off); }
    /// Lowers the level ahead of EQ/bass boosts by as much as they can add.
    void setAutoHeadroom(bool on) { dsp_.setAutoHeadroom(on); }
    /// The safety limiter after every stage. The ceiling is in dBFS (true-peak aware).
    void setLimiter(bool enabled, double ceilingDbfs) { dsp_.setLimiter(enabled, ceilingDbfs); }

    /// How much audio is mixed ahead of the speakers, in ms: smaller = controls act sooner, larger = more
    /// resistance to a stalled thread. The engine raises it by itself if it ever runs dry.
    /// How long before a song ends the NEXT one is opened and decoding (default 10 s; 25 s for a stream; 0 = only
    /// when the change happens). Opening a file or a stream takes tens to hundreds of milliseconds, far more than
    /// the short output queue holds, so it must be done ahead of time or the change is heard as a stutter.
    void setPrefetchSeconds(double seconds) { prefetchSeconds_.store(seconds, std::memory_order_relaxed); }
    double prefetchSeconds() const { return prefetchSeconds_.load(std::memory_order_relaxed); }

    /// Tests only: makes every song opened afterwards take this much longer to start decoding (a slow disk or
    /// network), so the effect of opening a song late can be measured.
    void setSlotOpenDelayForTesting(int ms) { slotOpenDelayMs_.store(ms, std::memory_order_relaxed); }

    void setOutputQueueMs(int ms);
    int outputQueueMs() const { return outputQueueMs_.load(std::memory_order_relaxed); }

    /// Chooses the output device (opaque id from AudioDeviceManager; "" = system default).
    bool setOutputDevice(const std::string& opaqueId);
    std::string outputDeviceId() const;
    AudioRouteInfo outputRoute() const { return sink_->route(); }

    EngineTelemetry telemetry();
    LoudnessStatus loudnessStatus() const;
    TransitionReport lastTransition() const;

private:
    void runEngineThread();
    void playQueue();

    // Set by runEngineThread() between runs of playQueue() (engine thread only):
    // the next run begins its first track at this offset and keeps the
    // current track's serial instead of announcing a new track. Used when
    // the user seeks within a track whose audio had already been fully produced.
    bool restartRun_ = false;
    double restartOffsetSeconds_ = 0.0;

    static constexpr std::size_t kOutputBufferCapacity = 480000; // ~5s stereo @ 48kHz

    // Mono history of everything pushed to the output, for copyRecentAudio().
    // Must be larger than the output buffer (in frames) plus the largest
    // window a reader may ask for, so the window being read is never the
    // region being overwritten.
    static constexpr std::size_t kHistoryFrames = 1u << 19;
    static_assert(kHistoryFrames > kOutputBufferCapacity + 16384, "history must outlast the output buffer");

    /// Where a track (or a seek within it) begins in the OUTPUT stream.
    /// position(at output frame f) = trackFrameAtStart + (f - outputFrame).
    struct TrackMarker {
        std::uint64_t outputFrame = 0;
        std::uint64_t serial = 0;
        std::string path;
        double sampleRate = 0.0;
        double durationSeconds = 0.0;
        long trackFrameAtStart = 0;
    };
    /// Frames the sound device (or test sink) has taken so far; one monotonic number.
    std::uint64_t consumedFrames() const;
    void addMarker(std::uint64_t outputFrame, const std::string& path, double sampleRate, double durationSeconds,
                   long trackFrameAtStart, bool newTrack);

    /// Engine thread only, while nothing is being produced. If a seek, skip
    /// or playNow is pending, resolves it against what is audible: discards
    /// the output buffer, puts the right tracks back at the front of the
    /// queue and sets `runAgain`. Returns true if a request was handled.
    bool applyTransportRequest(bool& runAgain);

    double sampleRate_ = 48000.0;
    int channelCount_ = 2;
    bool prepared_ = false;

    // Settings that can change while playing; always accessed under settingsMutex_.
    std::mutex settingsMutex_;
    double crossfadeDurationSeconds_ = 3.0;
    TransitionMode transitionMode_ = TransitionMode::SimpleCrossfade;
    TransitionOptions transitionOptions_;
    std::function<void(const std::string&)> transitionLogger_;
    double firstTrackStartOffsetSeconds_ = 0.0;
    std::shared_ptr<TrackAnalysisCache> sharedAnalysisCache_;
    std::shared_ptr<SkipRegistry> skipRegistry_;  // guarded by settingsMutex_

    // Plugin audio filters: built by setPluginFilters() on the caller's thread, picked up by the engine thread.
    struct PluginChain;
    std::mutex pluginMutex_;
    std::shared_ptr<PluginChain> pluginChain_;
    std::atomic<std::uint32_t> pluginGeneration_{0};
    std::shared_ptr<PluginChain> activeChain_;        // engine thread only
    std::uint32_t seenPluginGeneration_ = 0;          // engine thread only

    // The tone and safety stages: run by the engine thread, controlled from any thread.
    PlaybackDsp dsp_;
    std::atomic<int> bs2bPreset_{static_cast<int>(BS2B::Preset::Normal)};
    std::atomic<bool> bs2bEnabled_{true};
    std::atomic<bool> monoOutput_{false};
    std::atomic<bool> gapless_{true};

    Crossfader crossfader_;
    RingBuffer<float> outputBuffer_;
    std::unique_ptr<IAudioSink> sink_;

    mutable std::mutex queueMutex_;
    std::deque<std::string> queue_;
    std::optional<std::string> playNowPath_;  // guarded by queueMutex_
    std::optional<std::vector<std::string>> pendingOrder_;  // guarded by queueMutex_ (playOrder)
    // A track popped from the queue whose marker hasn't been registered yet
    // (it is being opened/analysed). Without this it would be in neither the
    // queue nor the markers, so upcomingPaths() would flicker and a skip
    // would lose it. Guarded by queueMutex_.
    std::optional<std::string> inFlightPath_;
    std::shared_ptr<TrackAnalysisCache> runCache_;  // engine thread only

    // Transport state.
    std::atomic<bool> paused_{false};
    std::atomic<float> volume_{1.0f};
    std::atomic<bool> started_{false};
    std::atomic<bool> seekPending_{false};
    std::atomic<double> seekTargetSeconds_{0.0};
    std::atomic<bool> skipPending_{false};

    std::atomic<std::uint64_t> framesPushed_{0};  // frames handed to the output buffer, ever
    std::vector<float> history_;                   // kHistoryFrames mono samples (ring)
    mutable std::mutex markersMutex_;
    mutable std::deque<TrackMarker> markers_;      // pruned lazily by snapshot()
    // While the output buffer is being flushed (seek/skip) its contents briefly
    // count as "consumed", so snapshot() would show a position leap. It shows
    // the last good view instead. Both guarded by markersMutex_.
    bool flushing_ = false;
    mutable TransportSnapshot lastView_;
    std::uint64_t serialCounter_ = 0;              // guarded by markersMutex_

    // Loudness balance (guarded by settingsMutex_ unless noted).
    LoudnessSettings loudnessSettings_;
    std::atomic<std::uint32_t> loudnessGeneration_{0};
    std::shared_ptr<LoudnessCache> loudnessCache_;
    std::function<std::string(const std::string&)> albumResolver_;
    mutable std::mutex transitionMutex_;
    TransitionReport transitionReport_;
    mutable std::mutex loudnessStatusMutex_;
    LoudnessStatus loudnessStatus_;
    std::string albumKey_;            // engine thread only
    double albumRefGainDb_ = 0.0;     // engine thread only
    bool haveAlbumRef_ = false;       // engine thread only

    std::atomic<double> prefetchSeconds_{10.0};
    std::atomic<int> slotOpenDelayMs_{0};
    std::atomic<int> outputQueueMs_{150};
    std::atomic<std::uint64_t> starvations_{0};
    bool outputPrimed_ = false;       // engine thread only

    std::thread engineThread_;
    std::atomic<bool> running_{false};
    std::atomic<bool> stopRequested_{false};
};

} // namespace lyric::core
