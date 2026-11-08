#pragma once

#include "YtDlp.hpp"

#include <QJsonObject>
#include <QObject>
#include <QProcess>
#include <QString>
#include <QStringList>
#include <QThread>

#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <vector>

namespace lyric::ui {

/// A few small helper programs (python running yt-dlp as a library) that stay open between songs.
///
/// Looking a song up by starting yt-dlp from scratch costs several seconds each time: Python starts,
/// all of yt-dlp loads, YouTube's player script is fetched and read again. A helper that stays open
/// pays all of that once, so a look-up is just the question to YouTube (about a second).
///
/// It is a speed-up and nothing more: if no python with the yt_dlp module is found, or a helper
/// misbehaves, `resolve` says so (`workerFailed`) and the caller falls back to running yt-dlp as before.
///
/// The pool lives on its own thread (it owns the processes); `resolve` may be called from any thread
/// except the GUI thread and blocks until the answer is known.
class YtWorkerPool : public QObject {
    Q_OBJECT

public:
    enum class State { Idle, Starting, Ready, Unavailable };

    explicit YtWorkerPool(std::shared_ptr<const YtDlp> ytdlp, int workers = 2);
    ~YtWorkerPool() override;

    /// Starts the helpers in the background. Safe to call again.
    void start();
    /// Closes the helpers and starts again (after yt-dlp was updated, or the browser login changed).
    void restart();

    State state() const { return state_.load(); }
    /// "python found at ..." or the reason the helpers cannot be used.
    QString detail() const;

    /// The python programs to try, in order (default: next to yt-dlp, then PATH). Public for tests.
    void setPythonCandidates(const QStringList& candidates);
    /// Where the helper's script is written (default: Lyric's tools folder). Public for tests.
    void setScriptPath(const QString& path);

    /// Looks `videoId` up (yt-dlp's `-J` fields: url, ext, abr, http_headers ...).
    /// On failure returns nullopt and fills `error`; `workerFailed` tells "the helper is not usable"
    /// (try another way) apart from "YouTube said no" (the video is unavailable).
    std::optional<QJsonObject> resolve(const QString& videoId, int timeoutMs, QString* error, bool* workerFailed);

    /// The picture and the sound of a video as separate streams (`requested_formats`), best H.264 + AAC up to 1080p.
    /// Same rules as resolve().
    std::optional<QJsonObject> resolveStreams(const QString& videoId, int timeoutMs, QString* error, bool* workerFailed);

    /// A listing the way `yt-dlp --flat-playlist -J TARGET` gives it (search results, a playlist, a channel), without
    /// starting yt-dlp for it. `count` limits the entries.
    std::optional<QJsonObject> flat(const QString& target, int count, int timeoutMs, QString* error, bool* workerFailed);

signals:
    void stateChanged();

private slots:
    void doStart();
    void doStop();
    void doSubmit(quint64 id, const QString& line);
    void doAbandon(quint64 id);

private:
    struct Pending {
        std::mutex mutex;
        std::condition_variable done;
        bool finished = false;
        bool ok = false;
        bool workerFailed = false;
        QJsonObject info;
        QString error;
    };
    struct Worker {
        QProcess* process = nullptr;
        QByteArray buffer;
        bool ready = false;
        quint64 busyWith = 0;
    };

    QStringList buildCandidates() const;
    bool ensureScript(QString* error);
    void tryCandidate(int index);
    void spawn(int slot);
    void onOutput(int slot);
    void onFinished(int slot);
    void handleLine(int slot, const QByteArray& line);
    void completePending(quint64 id, bool ok, const QJsonObject& info, const QString& error, bool workerFailed);
    void failEverything(const QString& reason);
    void pump();
    void setState(State state, const QString& detail);
    std::optional<QJsonObject> request(const std::function<QString(quint64)>& makeLine, int timeoutMs, QString* error, bool* workerFailed);

    std::shared_ptr<const YtDlp> ytdlp_;
    int workerCount_;
    QThread thread_;

    std::atomic<State> state_{State::Idle};
    mutable std::mutex mutex_;  // guards pending_ and detail_
    std::map<quint64, std::shared_ptr<Pending>> pending_;
    QString detail_;
    std::atomic<quint64> nextId_{1};
    std::atomic<bool> stopping_{false};

    // Used only on the pool's own thread:
    std::vector<Worker> workers_;
    std::deque<std::pair<quint64, QString>> queue_;  // (request id, the JSON line to send)
    QStringList candidates_;
    QStringList candidateOverride_;
    QString scriptPath_;
    QString python_;
    int candidateIndex_ = 0;
    int restarts_ = 0;
    bool started_ = false;
    QString cookies_;
};

} // namespace lyric::ui
