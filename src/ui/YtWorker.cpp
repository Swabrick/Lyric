#include "YtWorker.hpp"

#include "YtWorkerScript.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QMetaObject>
#include <QProcessEnvironment>
#include <QStandardPaths>
#include <QTimer>

#include <chrono>

namespace lyric::ui {

namespace {
constexpr int kStartupTimeoutMs = 25000;  // python + yt-dlp loading on a slow disk
constexpr int kMaxRestarts = 6;
}  // namespace

YtWorkerPool::YtWorkerPool(std::shared_ptr<const YtDlp> ytdlp, int workers)
    : QObject(nullptr), ytdlp_(std::move(ytdlp)), workerCount_(workers < 1 ? 1 : workers) {
    workers_.resize(static_cast<std::size_t>(workerCount_));
    moveToThread(&thread_);
    thread_.setObjectName(QStringLiteral("yt-workers"));
    thread_.start();
}

YtWorkerPool::~YtWorkerPool() {
    stopping_ = true;
    if (thread_.isRunning()) {
        QMetaObject::invokeMethod(this, "doStop", Qt::BlockingQueuedConnection);
        thread_.quit();
        thread_.wait(5000);
    }
}

void YtWorkerPool::setPythonCandidates(const QStringList& candidates) {
    std::lock_guard<std::mutex> lock(mutex_);
    candidateOverride_ = candidates;
}

void YtWorkerPool::setScriptPath(const QString& path) {
    std::lock_guard<std::mutex> lock(mutex_);
    scriptPath_ = path;
}

QString YtWorkerPool::detail() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return detail_;
}

void YtWorkerPool::setState(State state, const QString& detail) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        detail_ = detail;
    }
    state_ = state;
    emit stateChanged();
}

void YtWorkerPool::start() {
    if (state_.load() != State::Idle) {
        return;
    }
    QMetaObject::invokeMethod(this, "doStart", Qt::QueuedConnection);
}

void YtWorkerPool::restart() {
    QMetaObject::invokeMethod(this, [this] {
        doStop();
        stopping_ = false;
        restarts_ = 0;
        started_ = false;
        state_ = State::Idle;
        doStart();
    }, Qt::QueuedConnection);
}

QStringList YtWorkerPool::buildCandidates() const {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!candidateOverride_.isEmpty()) {
            return candidateOverride_;
        }
    }
    QStringList out;
    auto add = [&](const QString& path) {
        if (!path.isEmpty() && QFileInfo(path).isFile() && !out.contains(path)) {
            out << path;
        }
    };
    const QString exe = ytdlp_->executable();
    if (!exe.isEmpty()) {
        const QDir dir = QFileInfo(exe).absoluteDir();  // ...\Python314\Scripts  or  ...\venv\bin
        QDir parent = dir;
        const bool hasParent = parent.cdUp();
        for (const char* name : {"python.exe", "python3.exe", "python3", "python"}) {
            if (hasParent) add(parent.filePath(QLatin1String(name)));
            add(dir.filePath(QLatin1String(name)));
        }
    }
    for (const char* name : {"python", "python3", "py"}) {
        add(QStandardPaths::findExecutable(QLatin1String(name)));
    }
    return out;
}

bool YtWorkerPool::ensureScript(QString* error) {
    QString path;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        path = scriptPath_;
    }
    if (path.isEmpty()) {
        path = QDir(YtDlp::toolsDir()).filePath(QStringLiteral("lyric_ytworker.py"));
    }
    const QByteArray wanted = QByteArray(kYtWorkerScript).replace("\r\n", "\n");
    QFile existing(path);
    if (existing.open(QIODevice::ReadOnly) && existing.readAll() == wanted) {
        scriptPath_ = path;
        return true;
    }
    existing.close();
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile out(path);
    if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate) || out.write(wanted) != wanted.size()) {
        if (error) *error = tr("Lyric could not write its helper script to %1.").arg(path);
        return false;
    }
    out.close();
    scriptPath_ = path;
    return true;
}

void YtWorkerPool::doStart() {
    if (started_ || stopping_.load()) {
        return;
    }
    started_ = true;
    QString error;
    if (!ensureScript(&error)) {
        setState(State::Unavailable, error);
        failEverything(error);
        return;
    }
    candidates_ = buildCandidates();
    candidateIndex_ = 0;
    cookies_ = ytdlp_->cookiesBrowser();
    setState(State::Starting, tr("starting"));
    tryCandidate(0);
}

void YtWorkerPool::doStop() {
    stopping_ = true;
    for (Worker& worker : workers_) {
        if (worker.process) {
            worker.process->disconnect(this);
            if (worker.process->state() != QProcess::NotRunning) {
                worker.process->write("{\"cmd\":\"quit\"}\n");
                worker.process->closeWriteChannel();
                if (!worker.process->waitForFinished(300)) {
                    worker.process->kill();
                    worker.process->waitForFinished(1000);
                }
            }
            worker.process->deleteLater();
            worker.process = nullptr;
        }
        worker.ready = false;
        worker.busyWith = 0;
        worker.buffer.clear();
    }
    queue_.clear();
    failEverything(tr("Lyric is closing or restarting its yt-dlp helper."));
}

void YtWorkerPool::tryCandidate(int index) {
    candidateIndex_ = index;
    if (index >= candidates_.size()) {
        const QString reason = candidates_.isEmpty()
                                   ? tr("No Python was found next to yt-dlp or on the PATH.")
                                   : tr("None of the Python installs found has the yt_dlp module (pip install yt-dlp).");
        setState(State::Unavailable, reason);
        failEverything(reason);
        return;
    }
    python_ = candidates_[index];
    spawn(0);
    QTimer::singleShot(kStartupTimeoutMs, this, [this, index] {
        if (candidateIndex_ == index && state_.load() == State::Starting && !workers_[0].ready) {
            if (workers_[0].process) {
                workers_[0].process->disconnect(this);
                workers_[0].process->kill();
                workers_[0].process->deleteLater();
                workers_[0].process = nullptr;
            }
            tryCandidate(index + 1);
        }
    });
}

void YtWorkerPool::spawn(int slot) {
    Worker& worker = workers_[static_cast<std::size_t>(slot)];
    if (worker.process) {
        worker.process->disconnect(this);
        worker.process->deleteLater();
    }
    worker.ready = false;
    worker.busyWith = 0;
    worker.buffer.clear();
    auto* process = new QProcess(this);
    YtDlp::hideConsole(*process);
    process->setProgram(python_);
    QStringList args;
    if (QFileInfo(python_).completeBaseName().compare(QLatin1String("py"), Qt::CaseInsensitive) == 0) {
        args << QStringLiteral("-3");
    }
    args << QStringLiteral("-u") << scriptPath_;
    process->setArguments(args);
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("PYTHONIOENCODING"), QStringLiteral("utf-8"));
    env.insert(QStringLiteral("PYTHONUTF8"), QStringLiteral("1"));
    process->setProcessEnvironment(env);
    connect(process, &QProcess::readyReadStandardOutput, this, [this, slot] { onOutput(slot); });
    connect(process, &QProcess::readyReadStandardError, process, [process] { process->readAllStandardError(); });
    connect(process, &QProcess::finished, this, [this, slot] { onFinished(slot); });
    connect(process, &QProcess::errorOccurred, this, [this, slot](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) onFinished(slot);
    });
    worker.process = process;
    process->start();
}

void YtWorkerPool::onOutput(int slot) {
    Worker& worker = workers_[static_cast<std::size_t>(slot)];
    if (!worker.process) {
        return;
    }
    worker.buffer += worker.process->readAllStandardOutput();
    for (;;) {
        const int newline = worker.buffer.indexOf('\n');
        if (newline < 0) {
            break;
        }
        const QByteArray line = worker.buffer.left(newline).trimmed();
        worker.buffer.remove(0, newline + 1);
        if (!line.isEmpty()) {
            handleLine(slot, line);
        }
    }
}

void YtWorkerPool::handleLine(int slot, const QByteArray& line) {
    Worker& worker = workers_[static_cast<std::size_t>(slot)];
    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(line, &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject()) {
        return;  // not one of ours (a stray print)
    }
    const QJsonObject object = doc.object();
    if (object.contains(QLatin1String("ready"))) {
        if (!object.value(QLatin1String("ready")).toBool()) {
            // This python has no yt_dlp: try the next one (only the first helper decides).
            if (slot == 0 && state_.load() == State::Starting) {
                worker.process->disconnect(this);
                worker.process->kill();
                worker.process->deleteLater();
                worker.process = nullptr;
                tryCandidate(candidateIndex_ + 1);
            }
            return;
        }
        worker.ready = true;
        if (!cookies_.isEmpty()) {
            worker.process->write(QJsonDocument(QJsonObject{{QStringLiteral("cmd"), QStringLiteral("config")}, {QStringLiteral("cookies"), cookies_}}).toJson(QJsonDocument::Compact) + "\n");
        }
        if (slot == 0) {
            setState(State::Ready, tr("Python at %1, yt-dlp %2").arg(python_, object.value(QLatin1String("version")).toString()));
            for (int other = 1; other < workerCount_; ++other) {
                spawn(other);
            }
        }
        pump();
        return;
    }
    if (object.contains(QLatin1String("id"))) {
        const quint64 id = static_cast<quint64>(object.value(QLatin1String("id")).toDouble());
        if (worker.busyWith == id) {
            worker.busyWith = 0;
        }
        const bool ok = object.value(QLatin1String("ok")).toBool();
        completePending(id, ok, object.value(QLatin1String("info")).toObject(), object.value(QLatin1String("error")).toString(), false);
        pump();
    }
}

void YtWorkerPool::onFinished(int slot) {
    Worker& worker = workers_[static_cast<std::size_t>(slot)];
    const bool wasReady = worker.ready;
    const quint64 busy = worker.busyWith;
    worker.ready = false;
    worker.busyWith = 0;
    if (stopping_.load()) {
        return;
    }
    if (busy != 0) {
        completePending(busy, false, {}, tr("The yt-dlp helper stopped while looking this song up."), true);
    }
    if (!wasReady) {
        if (slot == 0 && state_.load() == State::Starting) {
            tryCandidate(candidateIndex_ + 1);  // python could not run at all
        }
        return;
    }
    if (++restarts_ > kMaxRestarts) {
        setState(State::Unavailable, tr("The yt-dlp helper keeps stopping."));
        failEverything(tr("The yt-dlp helper keeps stopping."));
        return;
    }
    QTimer::singleShot(300, this, [this, slot] {
        if (!stopping_.load()) {
            spawn(slot);
        }
    });
}

void YtWorkerPool::completePending(quint64 id, bool ok, const QJsonObject& info, const QString& error, bool workerFailed) {
    std::shared_ptr<Pending> pending;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        const auto it = pending_.find(id);
        if (it == pending_.end()) {
            return;  // nobody is waiting any more (it timed out)
        }
        pending = it->second;
        pending_.erase(it);
    }
    {
        std::lock_guard<std::mutex> lock(pending->mutex);
        pending->ok = ok;
        pending->info = info;
        pending->error = error;
        pending->workerFailed = workerFailed;
        pending->finished = true;
    }
    pending->done.notify_all();
}

void YtWorkerPool::failEverything(const QString& reason) {
    std::vector<quint64> ids;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        for (const auto& entry : pending_) ids.push_back(entry.first);
    }
    queue_.clear();
    for (quint64 id : ids) {
        completePending(id, false, {}, reason, true);
    }
}

void YtWorkerPool::pump() {
    for (std::size_t i = 0; i < workers_.size() && !queue_.empty(); ++i) {
        Worker& worker = workers_[i];
        if (!worker.ready || worker.busyWith != 0 || !worker.process) {
            continue;
        }
        const auto [id, line] = queue_.front();
        queue_.pop_front();
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (pending_.find(id) == pending_.end()) {
                --i;  // abandoned while it waited: try this worker again with the next request
                continue;
            }
        }
        worker.busyWith = id;
        worker.process->write(line.toUtf8() + "\n");
    }
}

void YtWorkerPool::doSubmit(quint64 id, const QString& line) {
    if (state_.load() == State::Unavailable) {
        completePending(id, false, {}, detail(), true);
        return;
    }
    if (!started_) {
        doStart();
        if (state_.load() == State::Unavailable) {
            completePending(id, false, {}, detail(), true);
            return;
        }
    }
    queue_.emplace_back(id, line);
    pump();
}

void YtWorkerPool::doAbandon(quint64 id) {
    for (Worker& worker : workers_) {
        if (worker.busyWith == id && worker.process) {
            worker.busyWith = 0;
            worker.process->kill();  // it is stuck on this one; onFinished starts a fresh helper
        }
    }
}

std::optional<QJsonObject> YtWorkerPool::resolve(const QString& videoId, int timeoutMs, QString* error, bool* workerFailed) {
    return request([&](quint64 id) {
        return QString::fromUtf8(QJsonDocument(QJsonObject{{QStringLiteral("id"), static_cast<double>(id)}, {QStringLiteral("video"), videoId}}).toJson(QJsonDocument::Compact));
    }, timeoutMs, error, workerFailed);
}

std::optional<QJsonObject> YtWorkerPool::resolveStreams(const QString& videoId, int timeoutMs, QString* error, bool* workerFailed) {
    return request([&](quint64 id) {
        return QString::fromUtf8(QJsonDocument(QJsonObject{{QStringLiteral("id"), static_cast<double>(id)}, {QStringLiteral("cmd"), QStringLiteral("streams")},
                                                           {QStringLiteral("video"), videoId}}).toJson(QJsonDocument::Compact));
    }, timeoutMs, error, workerFailed);
}

std::optional<QJsonObject> YtWorkerPool::flat(const QString& target, int count, int timeoutMs, QString* error, bool* workerFailed) {
    return request([&](quint64 id) {
        return QString::fromUtf8(QJsonDocument(QJsonObject{{QStringLiteral("id"), static_cast<double>(id)}, {QStringLiteral("cmd"), QStringLiteral("flat")},
                                                           {QStringLiteral("target"), target}, {QStringLiteral("count"), count}}).toJson(QJsonDocument::Compact));
    }, timeoutMs, error, workerFailed);
}

std::optional<QJsonObject> YtWorkerPool::request(const std::function<QString(quint64)>& makeLine, int timeoutMs, QString* error, bool* workerFailed) {
    if (workerFailed) *workerFailed = false;
    if (state_.load() == State::Unavailable) {
        if (workerFailed) *workerFailed = true;
        if (error) *error = detail();
        return std::nullopt;
    }
    auto pending = std::make_shared<Pending>();
    const quint64 id = nextId_++;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        pending_[id] = pending;
    }
    QMetaObject::invokeMethod(this, "doSubmit", Qt::QueuedConnection, Q_ARG(quint64, id), Q_ARG(QString, makeLine(id)));

    std::unique_lock<std::mutex> lock(pending->mutex);
    pending->done.wait_for(lock, std::chrono::milliseconds(timeoutMs), [&] { return pending->finished || stopping_.load(); });
    if (!pending->finished) {
        lock.unlock();
        {
            std::lock_guard<std::mutex> guard(mutex_);
            pending_.erase(id);
        }
        QMetaObject::invokeMethod(this, "doAbandon", Qt::QueuedConnection, Q_ARG(quint64, id));
        if (error) *error = tr("The online service took too long to answer.");
        return std::nullopt;
    }
    if (!pending->ok) {
        if (workerFailed) *workerFailed = pending->workerFailed;
        if (error) *error = pending->error;
        return std::nullopt;
    }
    return pending->info;
}

} // namespace lyric::ui
