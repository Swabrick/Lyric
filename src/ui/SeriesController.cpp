#include "SeriesController.hpp"

#include "VideoController.hpp"

#include "Lyric/core/LocalBrowse.hpp"
#include "Lyric/core/PathUtil.hpp"

#include <QDir>
#include <QFileInfo>
#include <QMetaObject>
#include <QTimer>

#include <algorithm>
#include <set>

namespace lyric::ui {

namespace {

std::string utf8(const QString& s) {
    const QByteArray b = s.toUtf8();
    return std::string(b.constData(), static_cast<std::size_t>(b.size()));
}

QString fromUtf8(const std::string& s) {
    return QString::fromUtf8(s.c_str(), static_cast<qsizetype>(s.size()));
}

QString twoDigits(int n) {
    return QStringLiteral("%1").arg(n, 2, 10, QLatin1Char('0'));
}

/// {4,5,6,9} -> [{4,6},{9,9}]
std::vector<std::pair<int, int>> ranges(const std::vector<int>& numbers) {
    std::vector<std::pair<int, int>> out;
    for (int n : numbers) {
        if (!out.empty() && n == out.back().second + 1) {
            out.back().second = n;
        } else {
            out.push_back({n, n});
        }
    }
    return out;
}

} // namespace

SeriesController::SeriesController(VideoController* video, const QString& settingsPath, QObject* parent)
    : QObject(parent), video_(video), store_(utf8(settingsPath)) {
    store_.load();
    loadFolders();
    if (video_) {
        video_->setNextProvider([this](const QString& current) {
            if (!snapshot_) {
                return QString();
            }
            return fromUtf8(lyric::series::nextEpisodePath(*snapshot_, utf8(current)));
        });
        video_->setSubtitleProvider([this](const QString& path) { return subtitleFor(path); });
        // "Continue" on a show's card follows what was watched last.
        connect(video_, &VideoController::continueChanged, this, [this] {
            if (snapshot_) {
                rebuildCards();
            }
        });
    }
    if (!folders_.isEmpty()) {
        QTimer::singleShot(0, this, &SeriesController::rescan);
    }
}

SeriesController::~SeriesController() {
    cancel_ = true;
    if (worker_.joinable()) {
        worker_.join();
    }
}

void SeriesController::setProbe(lyric::series::SeriesLibrary::ProbeFunction probe) {
    library_ = lyric::series::SeriesLibrary(std::move(probe));
}

void SeriesController::loadFolders() {
    folders_.clear();
    const int count = store_.getInt("series.folders.count", 0);
    for (int i = 0; i < count; ++i) {
        const QString f = fromUtf8(store_.getString("series.folder." + std::to_string(i)));
        if (!f.isEmpty() && !folders_.contains(f)) {
            folders_ << f;
        }
    }
}

void SeriesController::saveFolders() {
    store_.setInt("series.folders.count", static_cast<int>(folders_.size()));
    for (int i = 0; i < folders_.size(); ++i) {
        store_.setString("series.folder." + std::to_string(i), utf8(folders_[i]));
    }
    store_.save();
}

void SeriesController::addFolder(const QUrl& folder) {
    addFolderPath(folder.isLocalFile() ? folder.toLocalFile() : folder.toString());
}

void SeriesController::addFolderPath(const QString& path) {
    const QString clean = QDir::cleanPath(path);
    if (clean.isEmpty() || folders_.contains(clean)) {
        return;
    }
    if (!QFileInfo(clean).isDir()) {
        emit message(tr("That folder does not exist"));
        return;
    }
    folders_ << clean;
    saveFolders();
    emit foldersChanged();
    rescan();
}

void SeriesController::removeFolder(const QString& path) {
    if (folders_.removeAll(path) > 0) {
        saveFolders();
        emit foldersChanged();
        rescan();
    }
}

void SeriesController::cancelScan() {
    cancel_ = true;
}

void SeriesController::waitForScan() {
    if (worker_.joinable()) {
        worker_.join();
    }
}

void SeriesController::rescan() {
    if (scanning_) {
        rescanQueued_ = true;  // the folders changed mid-scan: run again afterwards
        cancel_ = true;
        return;
    }
    startScan();
}

void SeriesController::startScan() {
    if (worker_.joinable()) {
        worker_.join();
    }
    cancel_ = false;
    done_ = 0;
    total_ = 0;
    scanning_ = true;
    progress_ = 0.0;
    emit scanningChanged();

    std::vector<std::filesystem::path> roots;
    for (const QString& f : folders_) {
        roots.push_back(lyric::core::pathFromUtf8(utf8(f)));
    }
    auto* pollTimer = new QTimer(this);
    pollTimer->setInterval(200);
    connect(pollTimer, &QTimer::timeout, this, [this] {
        const std::size_t total = total_.load();
        const double p = total > 0 ? static_cast<double>(done_.load()) / static_cast<double>(total) : 0.0;
        if (p != progress_) {
            progress_ = p;
            emit scanningChanged();
        }
    });
    pollTimer->start();

    worker_ = std::thread([this, roots = std::move(roots), library = library_, pollTimer]() {
        auto result = std::make_shared<lyric::series::SeriesSnapshot>(
            library.scan(roots, &cancel_, [this](std::size_t done, std::size_t total) {
                done_ = done;
                total_ = total;
            }));
        QMetaObject::invokeMethod(this, [this, result, pollTimer] {
            pollTimer->stop();
            pollTimer->deleteLater();
            finishScan(result);
        }, Qt::QueuedConnection);
    });
}

void SeriesController::finishScan(std::shared_ptr<const lyric::series::SeriesSnapshot> snapshot) {
    scanning_ = false;
    progress_ = 1.0;
    const bool again = rescanQueued_;
    rescanQueued_ = false;
    if (!again) {
        snapshot_ = std::move(snapshot);
        rebuildCards();
    }
    emit scanningChanged();
    if (again) {
        startScan();
    }
}

// ---------------------------------------------------------------- the data the screen shows

QString SeriesController::episodeLabel(const lyric::series::EpisodeEntry& e) const {
    if (e.endNumber && *e.endNumber != e.number) {
        return QStringLiteral("E%1–E%2").arg(twoDigits(e.number), twoDigits(*e.endNumber));
    }
    return QStringLiteral("E%1").arg(twoDigits(e.number));
}

QString SeriesController::subtitleFor(const QString& path) const {
    if (!snapshot_) {
        return {};
    }
    const std::string key = utf8(path);
    for (const auto& show : snapshot_->shows) {
        for (const auto& season : show.seasons) {
            for (const auto& e : season.episodes) {
                if (e.path == key) {
                    return QStringLiteral("%1 · S%2E%3").arg(fromUtf8(show.name), twoDigits(season.number), twoDigits(e.number));
                }
            }
        }
    }
    return {};
}

QString SeriesController::resumePathFor(const lyric::series::ShowEntry& show) const {
    if (!video_) {
        return {};
    }
    std::set<std::string> mine;
    for (const auto& season : show.seasons) {
        for (const auto& e : season.episodes) {
            mine.insert(e.path);
        }
    }
    for (const QVariant& v : video_->continueWatching()) {
        const QString path = v.toMap().value(QStringLiteral("path")).toString();
        if (mine.count(utf8(path))) {
            return path;
        }
    }
    return {};
}

void SeriesController::rebuildCards() {
    QVariantList cards;
    int episodes = 0;
    int missing = 0;
    int warnings = 0;
    if (snapshot_) {
        for (const auto& show : snapshot_->shows) {
            QVariantMap card;
            card[QStringLiteral("name")] = fromUtf8(show.name);
            card[QStringLiteral("seasons")] = static_cast<int>(show.seasons.size());
            card[QStringLiteral("episodes")] = show.episodeCount;
            card[QStringLiteral("missing")] = show.missingCount;
            card[QStringLiteral("anomalies")] = show.anomalyCount;
            const QString resume = resumePathFor(show);
            card[QStringLiteral("resumePath")] = resume;
            card[QStringLiteral("resumeLabel")] = subtitleFor(resume);
            cards << card;
            episodes += show.episodeCount;
            missing += show.missingCount;
            warnings += show.anomalyCount;
        }
    }
    shows_ = cards;

    // The same videos arranged by where they are stored: every video folder with its series and
    // its movies (video files whose names carry no season / episode numbers).
    videoLocations_.clear();
    if (snapshot_) {
        for (const QString& folder : std::as_const(folders_)) {
            const std::string root = utf8(folder);
            QVariantList items;
            for (const auto& show : snapshot_->shows) {
                const bool inside = std::any_of(show.seasons.begin(), show.seasons.end(), [&](const auto& season) {
                    return std::any_of(season.episodes.begin(), season.episodes.end(),
                                       [&](const auto& e) { return lyric::core::isUnderFolder(e.path, root); });
                });
                if (!inside) {
                    continue;
                }
                QVariantMap item;
                item[QStringLiteral("kind")] = QStringLiteral("show");
                item[QStringLiteral("title")] = fromUtf8(show.name);
                item[QStringLiteral("name")] = fromUtf8(show.name);
                item[QStringLiteral("subtitle")] = tr("%n episode(s)", "", show.episodeCount) + QStringLiteral(" \u2022 ") +
                                                    tr("%n season(s)", "", static_cast<int>(show.seasons.size()));
                item[QStringLiteral("resumePath")] = resumePathFor(show);
                items << item;
            }
            std::vector<std::string> movies;
            for (const std::string& file : snapshot_->unparsed) {
                if (lyric::core::isUnderFolder(file, root)) {
                    movies.push_back(file);
                }
            }
            std::sort(movies.begin(), movies.end());
            for (const std::string& file : movies) {
                const QString path = fromUtf8(file);
                QString title = QFileInfo(path).completeBaseName();
                title.replace(QLatin1Char('.'), QLatin1Char(' ')).replace(QLatin1Char('_'), QLatin1Char(' '));
                QVariantMap item;
                item[QStringLiteral("kind")] = QStringLiteral("movie");
                item[QStringLiteral("title")] = title.simplified();
                item[QStringLiteral("subtitle")] = QFileInfo(path).suffix().toUpper();
                item[QStringLiteral("path")] = path;
                items << item;
            }
            if (items.isEmpty()) {
                continue;
            }
            QVariantMap location;
            location[QStringLiteral("path")] = folder;
            location[QStringLiteral("name")] = QFileInfo(folder).fileName().isEmpty() ? folder : QFileInfo(folder).fileName();
            location[QStringLiteral("kind")] = QStringLiteral("video");
            location[QStringLiteral("count")] = static_cast<int>(items.size());
            location[QStringLiteral("items")] = items;
            videoLocations_ << location;
        }
    }
    if (cards.isEmpty()) {
        summary_ = folders_.isEmpty() ? tr("Add a folder with your shows to get started.") : tr("No episodes found yet.");
    } else {
        summary_ = tr("%n show(s)", "", static_cast<int>(cards.size())) + QStringLiteral(", ") + tr("%n episode(s)", "", episodes);
        if (missing > 0) {
            summary_ += QStringLiteral(", ") + tr("%1 missing").arg(missing);
        }
        if (warnings > 0) {
            summary_ += QStringLiteral(", ") + tr("%n quality warning(s)", "", warnings);
        }
    }
    emit seriesChanged();
}

QVariantMap SeriesController::showDetail(const QString& name) const {
    QVariantMap detail;
    if (!snapshot_) {
        return detail;
    }
    for (const auto& show : snapshot_->shows) {
        if (fromUtf8(show.name) != name) {
            continue;
        }
        detail[QStringLiteral("name")] = name;
        QVariantList seasons;
        for (const auto& season : show.seasons) {
            QVariantMap s;
            s[QStringLiteral("number")] = season.number;
            s[QStringLiteral("title")] = season.numberInferred ? tr("Episodes") : tr("Season %1").arg(season.number);
            s[QStringLiteral("missingText")] = fromUtf8(season.missingText);
            s[QStringLiteral("anomalyCount")] = season.anomalyCount;
            s[QStringLiteral("episodeCount")] = static_cast<int>(season.episodes.size());

            // Episodes in order, with a flagged row wherever a run of numbers is missing.
            const auto gaps = ranges(season.missingEpisodes);
            std::size_t nextGap = 0;
            QVariantList rows;
            auto gapRow = [&](std::pair<int, int> r) {
                QVariantMap g;
                g[QStringLiteral("kind")] = QStringLiteral("gap");
                g[QStringLiteral("text")] = r.first == r.second
                    ? tr("Episode %1 is missing").arg(r.first)
                    : tr("Episodes %1–%2 are missing").arg(r.first).arg(r.second);
                return g;
            };
            for (const auto& e : season.episodes) {
                while (nextGap < gaps.size() && gaps[nextGap].second < e.number) {
                    rows << gapRow(gaps[nextGap++]);
                }
                QVariantMap row;
                row[QStringLiteral("kind")] = QStringLiteral("episode");
                row[QStringLiteral("number")] = e.number;
                row[QStringLiteral("label")] = episodeLabel(e);
                row[QStringLiteral("path")] = fromUtf8(e.path);
                row[QStringLiteral("fileName")] = fromUtf8(e.fileName);
                QStringList badges;
                if (e.info) {
                    for (const std::string& b : lyric::series::qualityBadges(*e.info)) {
                        badges << fromUtf8(b);
                    }
                }
                row[QStringLiteral("badges")] = badges;

                // Which of the badges (resolution, frame rate, audio layout - in that order, when present) differ from the season.
                bool resolution = false, frameRate = false, audio = false;
                QStringList problems;
                for (const auto& a : e.anomalies) {
                    using lyric::series::AnomalyKind;
                    QString what;
                    switch (a.kind) {
                        case AnomalyKind::Resolution: resolution = true; what = tr("resolution"); break;
                        case AnomalyKind::FrameRate: frameRate = true; what = tr("frame rate"); break;
                        case AnomalyKind::AudioCodec: audio = true; what = tr("audio format"); break;
                        case AnomalyKind::AudioChannels: audio = true; what = tr("audio channels"); break;
                    }
                    const QString text = tr("%1: %2, rest of season %3").arg(what, fromUtf8(a.actual), fromUtf8(a.expected));
                    if (!problems.contains(text)) {
                        problems << text;
                    }
                }
                QVariantList flags;
                if (e.info) {
                    if (e.info->height > 0) flags << resolution;
                    if (e.info->frameRate > 0.0) flags << frameRate;
                    if (e.info->audioChannels > 0) flags << audio;
                }
                row[QStringLiteral("badgeFlags")] = flags;
                row[QStringLiteral("problems")] = problems;
                row[QStringLiteral("unreadable")] = !e.info.has_value();
                row[QStringLiteral("fraction")] = video_ ? video_->resumeInfo(fromUtf8(e.path)).value(QStringLiteral("fraction"), 0.0) : QVariant(0.0);
                rows << row;
            }
            s[QStringLiteral("rows")] = rows;
            seasons << s;
        }
        detail[QStringLiteral("seasons")] = seasons;
        return detail;
    }
    return detail;
}

// ---------------------------------------------------------------- playing

void SeriesController::playEpisode(const QString& path) {
    if (video_ && !path.isEmpty()) {
        video_->open(path);  // the next-episode provider continues the series by itself
    }
}

void SeriesController::playShow(const QString& name) {
    if (!video_ || !snapshot_) {
        return;
    }
    for (const auto& show : snapshot_->shows) {
        if (fromUtf8(show.name) != name) {
            continue;
        }
        QString path = resumePathFor(show);
        if (path.isEmpty()) {
            path = fromUtf8(lyric::series::firstEpisodePath(*snapshot_, show.name));
        }
        playEpisode(path);
        return;
    }
}

} // namespace lyric::ui
