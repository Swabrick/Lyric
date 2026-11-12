#pragma once

#include <QHash>
#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantMap>

#include "Lyric/core/DuplicateResolver.hpp"
#include "Lyric/core/PulseConfig.hpp"
#include "Lyric/core/PulseStore.hpp"
#include "Lyric/core/RadioPlanner.hpp"
#include "Lyric/core/RecommendationRanker.hpp"
#include "Lyric/core/SettingsStore.hpp"
#include "YtFeed.hpp"

#include <deque>
#include <memory>

namespace lyric::ui {

class PlayerController;

/// Lyric Pulse in the app: it learns from what is played (a profile derived from kept listening events), recognises
/// the same recording under different uploads, and chooses what an online Song Radio plays next (and what Discover
/// shows) with the engine in lyric::core: hard filters, a confidence-aware score, varied selection and a radio that
/// starts close and only then widens. Everything it keeps is on this computer, in its own database; the listener can
/// switch learning off and clear it (Settings, Privacy).
class PulseController : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool learning READ learning WRITE setLearning NOTIFY learningChanged)
    Q_PROPERTY(int rememberedEvents READ rememberedEvents NOTIFY learningChanged)

public:
    explicit PulseController(QObject* parent = nullptr);

    /// Opens (creating) `pulse.sqlite3` and `pulse.ini` in `directory`.
    bool open(const QString& directory);
    void attach(PlayerController* player);

    bool learning() const { return settings_.getBool("learning", true); }
    void setLearning(bool on);
    int rememberedEvents() const { return static_cast<int>(store_.eventCount()); }

    /// Forgets everything learned (listening events and what was shown). Recordings are only identities and stay.
    Q_INVOKABLE void clearLearning();
    /// "Not interested": an explicit dislike of this song's artist for recommendations.
    Q_INVOKABLE void notInterested(const QVariantMap& item);
    /// An explicit like (a strong signal for the profile).
    Q_INVOKABLE void liked(const QVariantMap& item);

    // ---- Song Radio ----
    /// A new radio about `seed`: what is already in its list counts as queued (never offered again).
    void beginRadio(const FeedItem& seed, const QList<FeedItem>& alreadyQueued);
    /// The next songs of the radio, in play order, chosen from `candidates` (a source's "more like this"), at most `count`.
    /// Duplicates of one recording, versions of the seed, what was queued, disliked artists and explicit songs (when
    /// switched off) are left out; the rest is ranked, kept varied and ordered. Never longer than there are good songs.
    QList<FeedItem> chooseRadio(const QList<FeedItem>& candidates, int count);
    bool radioActive() const { return radioActive_; }

    // ---- Discover ----
    /// Drops repeats of one recording from the sections (and across them), keeping the first. Albums, playlists and
    /// artists are untouched; a section left empty stays empty (the caller removes it).
    void dedupeSections(QList<FeedSection>& sections) const;
    /// The same for shelves as the page uses them ({title, source, items: [card]}): repeats of one recording are dropped
    /// from the cards, across all the shelves given, and a shelf left empty is removed.
    QVariantList dedupeShelves(const QVariantList& shelves) const;
    /// Remembers that these cards were shown (a card shown again and again is scored down).
    void noteShown(const QList<FeedItem>& items, const QString& surface);

    /// Why a recommended song was chosen ("same_artist", "matches_your_taste" ...), empty when unknown.
    Q_INVOKABLE QStringList reasonsFor(const QString& videoId) const;

    const lyric::core::PulseConfig& config() const { return config_; }

signals:
    void learningChanged();

private:
    struct Known {
        FeedItem item;
        lyric::core::RecommendationCandidate candidate;
    };

    lyric::core::RecommendationCandidate candidateFor(const FeedItem& item, const QString& origin, double rank) const;
    lyric::core::RecommendationContext contextFor(const lyric::core::TrackFeatureSet& seed) const;
    std::vector<lyric::core::ListeningEvent> allEvents() const;
    void refreshProfiles() const;
    void onSongLeft(const QString& address, const QString& title, const QString& artist, const QString& genre, double fraction, double bpm, double energy);
    void onSongStarted(const QString& address);
    static QString artistOf(const FeedItem& item);
    static QString videoIdOfAddress(const QString& address);

    lyric::core::PulseConfig config_;
    lyric::core::PulseStore store_;
    lyric::core::SettingsStore settings_;
    PlayerController* player_ = nullptr;
    QString sessionId_;

    // ---- the radio in progress ----
    bool radioActive_ = false;
    lyric::core::RadioSession radio_;
    FeedItem radioSeed_;
    lyric::core::RecommendationCandidate seedCandidate_;
    QHash<QString, Known> radioItems_;        ///< by video id: everything queued by this radio
    QHash<QString, QStringList> reasons_;     ///< by video id
    std::deque<lyric::core::TrackFeatureSet> recentFeatures_;
    std::deque<lyric::core::RecordingIdentity> recentIdentities_;

    // ---- profiles, rebuilt when events change ----
    mutable lyric::core::TasteProfile longTerm_;
    mutable lyric::core::TasteProfile sessionTaste_;
    mutable qint64 profilesBuiltAt_ = 0;
    mutable std::size_t profilesBuiltForEvents_ = static_cast<std::size_t>(-1);
};

} // namespace lyric::ui
