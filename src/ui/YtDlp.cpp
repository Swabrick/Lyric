#include "YtDlp.hpp"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QJsonParseError>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QStandardPaths>

namespace lyric::ui {

namespace {


QString exeName(const QString& base) {
#ifdef Q_OS_WIN
    return base + QStringLiteral(".exe");
#else
    return base;
#endif
}

bool isRunnableFile(const QString& path) {
    const QFileInfo info(path);
    return info.exists() && info.isFile();
}

} // namespace

QString YtDlp::toolsDir() {
    return QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)).filePath(QStringLiteral("tools"));
}

void YtDlp::setConfiguredPaths(const QString& ytdlp, const QString& ffmpeg) {
    std::lock_guard<std::mutex> lock(mutex_);
    configuredYtdlp_ = ytdlp.trimmed();
    configuredFfmpeg_ = ffmpeg.trimmed();
}

void YtDlp::setCookiesBrowser(const QString& browser) {
    std::lock_guard<std::mutex> lock(mutex_);
    cookiesBrowser_ = browser.trimmed();
}

QString YtDlp::executable() const {
    QString configured;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        configured = configuredYtdlp_;
    }
    if (!configured.isEmpty() && isRunnableFile(configured)) {
        return configured;
    }
    const QString beside = QDir(QCoreApplication::applicationDirPath()).filePath(exeName(QStringLiteral("yt-dlp")));
    if (isRunnableFile(beside)) {
        return beside;
    }
    const QString installed = QDir(toolsDir()).filePath(exeName(QStringLiteral("yt-dlp")));
    if (isRunnableFile(installed)) {
        return installed;
    }
    return QStandardPaths::findExecutable(QStringLiteral("yt-dlp"));
}

QString YtDlp::ffmpeg() const {
    QString configured;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        configured = configuredFfmpeg_;
    }
    if (!configured.isEmpty() && isRunnableFile(configured)) {
        return configured;
    }
    const QString beside = QDir(QCoreApplication::applicationDirPath()).filePath(exeName(QStringLiteral("ffmpeg")));
    if (isRunnableFile(beside)) {
        return beside;
    }
    const QString installed = QDir(toolsDir()).filePath(exeName(QStringLiteral("ffmpeg")));
    if (isRunnableFile(installed)) {
        return installed;
    }
    const QString onPath = QStandardPaths::findExecutable(QStringLiteral("ffmpeg"));
    if (!onPath.isEmpty()) {
        return onPath;
    }
#ifdef Q_OS_WIN
    for (const QString& root : {QStringLiteral("C:/msys64/clang64/bin"), QStringLiteral("C:/msys64/ucrt64/bin"),
                                QStringLiteral("C:/msys64/mingw64/bin")}) {
        const QString candidate = QDir(root).filePath(QStringLiteral("ffmpeg.exe"));
        if (isRunnableFile(candidate)) {
            return candidate;
        }
    }
#endif
    return {};
}

QStringList YtDlp::commonArgs() const {
    QStringList args = {QStringLiteral("--ignore-config"), QStringLiteral("--no-colors"), QStringLiteral("--no-warnings")};
    QString browser;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        browser = cookiesBrowser_;
    }
    if (!browser.isEmpty()) {
        args << QStringLiteral("--cookies-from-browser") << browser;
    }
    return args;
}

void YtDlp::hideConsole(QProcess& process) {
#ifdef Q_OS_WIN
    process.setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments* args) {
        args->flags |= 0x08000000;  // CREATE_NO_WINDOW
    });
#else
    Q_UNUSED(process);
#endif
}

QProcess* YtDlp::makeProcess(const QStringList& args, QObject* parent) const {
    auto* process = new QProcess(parent);
    hideConsole(*process);
    process->setProgram(executable());
    process->setArguments(commonArgs() + args);
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("PYTHONIOENCODING"), QStringLiteral("utf-8"));
    env.insert(QStringLiteral("PYTHONUTF8"), QStringLiteral("1"));
    process->setProcessEnvironment(env);
    return process;
}

QString YtDlp::friendlyError(const QString& stderrText, const QString& fallback) {
    QString line;
    const QStringList lines = stderrText.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    for (auto it = lines.crbegin(); it != lines.crend(); ++it) {
        if (it->contains(QLatin1String("ERROR"))) {
            line = it->trimmed();
            break;
        }
    }
    if (line.isEmpty() && !lines.isEmpty()) {
        line = lines.last().trimmed();
    }
    const QString lower = line.toLower();
    if (lower.contains(QLatin1String("sign in to confirm")) || lower.contains(QLatin1String("not a bot"))) {
        return QObject::tr("The service wants proof you are not a robot. Update yt-dlp (Settings) or choose a browser to borrow its login.");
    }
    if (lower.contains(QLatin1String("private video"))) return QObject::tr("This video is private.");
    if (lower.contains(QLatin1String("video unavailable")) || lower.contains(QLatin1String("not available")))
        return QObject::tr("This video is not available (removed, or blocked in your country).");
    if (lower.contains(QLatin1String("age")) && lower.contains(QLatin1String("restrict")))
        return QObject::tr("This video is age-restricted. Choose a browser with a login in Settings.");
    if (lower.contains(QLatin1String("http error 403"))) return QObject::tr("The service refused the request (403). Updating yt-dlp usually fixes this.");
    if (lower.contains(QLatin1String("unable to download")) || lower.contains(QLatin1String("urlopen error")) ||
        lower.contains(QLatin1String("getaddrinfo")) || lower.contains(QLatin1String("timed out")))
        return QObject::tr("Could not reach the online service. Check the internet connection.");
    if (lower.contains(QLatin1String("ffmpeg")) && (lower.contains(QLatin1String("not found")) || lower.contains(QLatin1String("not installed"))))
        return QObject::tr("ffmpeg was not found. Install it or set its location in Settings.");
    if (!line.isEmpty()) {
        QString shown = line;
        shown.remove(QRegularExpression(QStringLiteral("^ERROR:\\s*(\\[[^\\]]*\\]\\s*)?")));
        return shown.left(200);
    }
    return fallback;
}

YtDlp::Result YtDlp::runBlocking(const QStringList& args, int timeoutMs, bool expectJson) const {
    Result result;
    if (executable().isEmpty()) {
        result.error = QObject::tr("yt-dlp was not found. Install it from Settings -> Online.");
        return result;
    }
    QProcess process;
    hideConsole(process);
    process.setProgram(executable());
    process.setArguments(commonArgs() + args);
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("PYTHONIOENCODING"), QStringLiteral("utf-8"));
    env.insert(QStringLiteral("PYTHONUTF8"), QStringLiteral("1"));
    process.setProcessEnvironment(env);
    process.start();
    if (!process.waitForStarted(8000)) {
        result.error = QObject::tr("yt-dlp could not be started.");
        return result;
    }
    // Wait in short steps so that closing the application never has to wait for a slow answer.
    bool finished = false;
    for (int waited = 0; waited < timeoutMs && !cancelRuns_.load(); waited += 100) {
        if (process.waitForFinished(100)) {
            finished = true;
            break;
        }
    }
    if (!finished) {
        process.kill();
        process.waitForFinished(2000);
        result.error = cancelRuns_.load() ? QObject::tr("Stopped.") : QObject::tr("The online service took too long to answer.");
        return result;
    }
    result.rawOutput = process.readAllStandardOutput();
    const QString errText = QString::fromUtf8(process.readAllStandardError());
    if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0) {
        result.error = friendlyError(errText, QObject::tr("yt-dlp failed (code %1).").arg(process.exitCode()));
        return result;
    }
    if (expectJson) {
        QJsonParseError parseError;
        result.json = QJsonDocument::fromJson(result.rawOutput, &parseError);
        if (parseError.error != QJsonParseError::NoError || result.json.isNull()) {
            result.error = QObject::tr("yt-dlp gave an answer Lyric could not read.");
            return result;
        }
    }
    result.ok = true;
    return result;
}

} // namespace lyric::ui
