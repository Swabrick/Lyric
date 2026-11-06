#pragma once

#include <QByteArray>
#include <QJsonDocument>
#include <QProcess>
#include <QString>
#include <QStringList>

#include <atomic>
#include <mutex>

namespace lyric::ui {

/// The yt-dlp program, which knows how to turn a YouTube address into streams and files.
/// Lyric does not copy its (constantly changing) logic: it runs the program, so updating
/// yt-dlp is all it takes when YouTube changes something.
///
/// Where it looks, in order: the path chosen in Settings; beside lyric.exe; the Lyric tools
/// folder (where "Install" puts it); the PATH. ffmpeg (needed to merge video and audio, convert
/// formats and embed cover art) is found the same way, then in MSYS2's folders.
class YtDlp {
public:
    struct Result {
        bool ok = false;
        QJsonDocument json;
        QByteArray rawOutput;
        QString error;  ///< a sentence a person can act on, "" when ok
    };

    /// Where "Install yt-dlp" puts the program: <app data>/tools.
    static QString toolsDir();

    void setConfiguredPaths(const QString& ytdlp, const QString& ffmpeg);
    /// "chrome", "edge", "firefox", ... : lets yt-dlp use that browser's YouTube login (age limits, Premium).
    void setCookiesBrowser(const QString& browser);
    QString cookiesBrowser() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return cookiesBrowser_;
    }

    QString executable() const;  ///< "" if not found
    QString ffmpeg() const;      ///< "" if not found
    bool available() const { return !executable().isEmpty(); }

    /// Arguments every run starts with (ignore the user's config file, no colours, cookies...).
    QStringList commonArgs() const;

    /// Runs `yt-dlp <args>` and waits (call from a worker thread or the decode thread, never the
    /// GUI thread). `expectJson`: parse stdout as JSON.
    Result runBlocking(const QStringList& args, int timeoutMs, bool expectJson = true) const;

    /// A QProcess ready to start yt-dlp with `args` (no console window on Windows). The caller owns it.
    QProcess* makeProcess(const QStringList& args, QObject* parent = nullptr) const;

    /// Turns yt-dlp's last "ERROR:" line into advice.
    static QString friendlyError(const QString& stderrText, const QString& fallback = QString());

    /// Hides the console window a child program would otherwise open (Windows).
    static void hideConsole(QProcess& process);

    /// Makes every blocking run of THIS object give up and return at once (the application is closing).
    void cancelBlockingRuns() { cancelRuns_.store(true); }

private:
    mutable std::mutex mutex_;
    std::atomic<bool> cancelRuns_{false};
    QString configuredYtdlp_;
    QString configuredFfmpeg_;
    QString cookiesBrowser_;
};

} // namespace lyric::ui
