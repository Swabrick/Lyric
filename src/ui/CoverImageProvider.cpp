#include "CoverImageProvider.hpp"

#include <QElapsedTimer>
#include <QSaveFile>

#include <chrono>
#include <condition_variable>
#include <map>
#include <memory>
#include <mutex>
#include "Lyric/core/HttpInputStream.hpp"

#include "Lyric/core/MediaMetadata.hpp"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QDebug>
#include <QMap>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QMutex>
#include <QMutexLocker>
#include <QPainter>
#include <QPainterPath>
#include <QUrl>

#include <algorithm>

namespace lyric::ui {

CoverImageProvider::CoverImageProvider()
    : QQuickImageProvider(QQuickImageProvider::Image, QQmlImageProviderBase::ForceAsynchronousImageLoading) {}

QString CoverImageProvider::urlForPath(const QString& filePath, int roundPercent) {
    QString url = QStringLiteral("image://cover/") + QString::fromLatin1(QUrl::toPercentEncoding(filePath));
    if (roundPercent > 0) {
        url += QStringLiteral("?round=") + QString::number(roundPercent);
    }
    return url;
}

namespace {
QMutex g_externalMutex;
QMap<QString, QString>& externalCovers() {
    static QMap<QString, QString> covers;
    return covers;
}
} // namespace

QString CoverImageProvider::cachedThumbPath(const QString& url) {
    const QString hash = QString::fromLatin1(QCryptographicHash::hash(url.toUtf8(), QCryptographicHash::Sha1).toHex().left(24));
    const QString dir = QDir(QStandardPaths::writableLocation(QStandardPaths::CacheLocation)).filePath(QStringLiteral("thumbs"));
    return QDir(dir).filePath(hash + QStringLiteral(".jpg"));
}

namespace {

/// Other addresses worth trying for a YouTube video picture when the first one is missing or is a
/// format Qt cannot read: "maxresdefault" and "hq720" exist only for some videos, ".webp" needs a
/// plugin, while "hqdefault" / "mqdefault" are always there as JPEG.
QStringList pictureAlternatives(const QString& url) {
    QStringList out{url};
    static const QRegularExpression video(QStringLiteral("^(https?://i\\.ytimg\\.com/)(vi|vi_webp)/([A-Za-z0-9_-]{6,})/([a-z0-9_]+)\\.(jpg|webp)"));
    const auto m = video.match(url);
    if (m.hasMatch()) {
        const QString base = m.captured(1) + QStringLiteral("vi/") + m.captured(3) + QLatin1Char('/');
        for (const char* name : {"hq720", "hqdefault", "mqdefault", "default"}) {
            const QString candidate = base + QString::fromLatin1(name) + QStringLiteral(".jpg");
            if (!out.contains(candidate)) out << candidate;
        }
    } else if (url.endsWith(QLatin1String(".webp"))) {
        out << url.left(url.size() - 5) + QStringLiteral(".jpg");
    }
    return out;
}

QImage fetchOne(const QString& url, QString* why) {
    std::string error;
    const std::vector<std::uint8_t> bytes = lyric::core::HttpInputStream::fetchAll(
        url.toStdString(), 6 * 1024 * 1024, 6, &error, "Accept: image/jpeg,image/png,image/*;q=0.8\r\nReferer: https://www.youtube.com/\r\n");
    if (bytes.empty()) {
        *why = QString::fromStdString(error);
        return {};
    }
    const QByteArray data(reinterpret_cast<const char*>(bytes.data()), static_cast<qsizetype>(bytes.size()));
    QImage image = QImage::fromData(data);
    if (image.isNull()) *why = QStringLiteral("unreadable picture format");
    else {
        const QString file = CoverImageProvider::cachedThumbPath(url);
        QDir().mkpath(QFileInfo(file).absolutePath());
        QSaveFile out(file);  // written whole or not at all, so a cut-off download never becomes a broken cached picture
        if (out.open(QIODevice::WriteOnly)) {
            out.write(data);
            out.commit();
        }
    }
    return image;
}

/// A picture from the web, fetched (once) on the image-loading thread and kept on disk.
QImage loadRemoteImageNow(const QString& url) {
    QElapsedTimer total;
    total.start();
    const QString file = CoverImageProvider::cachedThumbPath(url);
    if (QFileInfo::exists(file)) {
        const QImage cached(file);
        if (!cached.isNull()) return cached;
    }
    // Plain blocking download (no event loop: this runs on Qt's image-loading thread). Tries the
    // address itself, then the always-available variants of a YouTube picture.
    QString why;
    for (const QString& candidate : pictureAlternatives(url)) {
        if (total.elapsed() > 12000) break;  // one picture never holds an image-loading thread for more than about 12 s
        const QString candidateFile = CoverImageProvider::cachedThumbPath(candidate);
        if (candidate != url && QFileInfo::exists(candidateFile)) {
            const QImage cached(candidateFile);
            if (!cached.isNull()) return cached;
        }
        const QImage image = fetchOne(candidate, &why);
        if (!image.isNull()) {
            if (candidate != url) {  // remember under the asked-for name too, so the next ask is instant
                QFile::copy(CoverImageProvider::cachedThumbPath(candidate), file);
            }
            return image;
        }
    }
    qWarning().noquote() << "Picture not loaded:" << url << "-" << why;
    return {};
}

/// Pictures being fetched right now: a second ask for the same address waits for the first instead of downloading again.
struct Flight {
    std::mutex mutex;
    std::condition_variable done;
    bool finished = false;
    QImage image;
};
std::mutex g_flightsMutex;
std::map<QString, std::shared_ptr<Flight>> g_flights;

QImage loadRemoteImage(const QString& url) {
    std::shared_ptr<Flight> mine;
    std::shared_ptr<Flight> theirs;
    {
        std::lock_guard<std::mutex> lock(g_flightsMutex);
        const auto it = g_flights.find(url);
        if (it != g_flights.end()) {
            theirs = it->second;
        } else {
            mine = std::make_shared<Flight>();
            g_flights[url] = mine;
        }
    }
    if (theirs) {
        std::unique_lock<std::mutex> lock(theirs->mutex);
        theirs->done.wait_for(lock, std::chrono::seconds(15), [&] { return theirs->finished; });
        return theirs->image;
    }
    const QImage image = loadRemoteImageNow(url);
    {
        std::lock_guard<std::mutex> lock(mine->mutex);
        mine->image = image;
        mine->finished = true;
    }
    mine->done.notify_all();
    {
        std::lock_guard<std::mutex> lock(g_flightsMutex);
        g_flights.erase(url);
    }
    return image;
}
} // namespace

void CoverImageProvider::setExternalCover(const QString& address, const QString& imageFile) {
    QMutexLocker lock(&g_externalMutex);
    externalCovers().insert(address, imageFile);
}

QImage CoverImageProvider::loadCover(const QString& filePath) {
    if (filePath.startsWith(QLatin1String("http://")) || filePath.startsWith(QLatin1String("https://"))) {
        return loadRemoteImage(filePath);
    }
    if (filePath.contains(QLatin1String("://"))) {
        QString file;
        {
            QMutexLocker lock(&g_externalMutex);
            file = externalCovers().value(filePath);
        }
        return file.isEmpty() ? QImage() : QImage(file);
    }
    const auto art = lyric::core::readCoverArt(filePath.toUtf8().toStdString());
    if (!art || art->bytes.empty()) {
        return {};
    }
    return QImage::fromData(art->bytes.data(), static_cast<int>(art->bytes.size()));
}

QImage CoverImageProvider::requestImage(const QString& id, QSize* size, const QSize& requestedSize) {
    // id = "<percent-encoded path>[?round=<percent>]"  (a literal '?' in a path is encoded as %3F)
    const qsizetype query = id.indexOf(QLatin1Char('?'));
    const QString encodedPath = query < 0 ? id : id.left(query);
    int roundPercent = 0;
    if (query >= 0 && id.mid(query + 1).startsWith(QLatin1String("round="))) {
        roundPercent = std::clamp(id.mid(query + 7).toInt(), 0, 50);
    }

    const QString filePath = QUrl::fromPercentEncoding(encodedPath.toUtf8());
    const QString key = id + QLatin1Char('|') + QString::number(requestedSize.width()) + QLatin1Char('x') +
                        QString::number(requestedSize.height());
    {
        QMutexLocker lock(&mutex_);
        if (const QImage* cached = cache_.object(key)) {
            if (size) {
                *size = cached->size();
            }
            return *cached;
        }
    }

    QImage image = loadCover(filePath);
    if (image.isNull()) {
        return {};  // QML sees Image.Error and shows its placeholder
    }

    if (requestedSize.isValid() && !requestedSize.isEmpty()) {
        // Fill the requested box exactly: scale to cover it, then crop the middle.
        const QImage scaled = image.scaled(requestedSize, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
        const QRect middle((scaled.width() - requestedSize.width()) / 2, (scaled.height() - requestedSize.height()) / 2,
                           requestedSize.width(), requestedSize.height());
        image = scaled.copy(middle);
    }

    if (roundPercent > 0) {
        QImage rounded(image.size(), QImage::Format_ARGB32_Premultiplied);
        rounded.fill(Qt::transparent);
        QPainter painter(&rounded);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setRenderHint(QPainter::SmoothPixmapTransform);
        const qreal radius = std::min(image.width(), image.height()) * roundPercent / 100.0;
        QPainterPath path;
        path.addRoundedRect(QRectF(QPointF(0, 0), QSizeF(image.size())), radius, radius);
        painter.setClipPath(path);
        painter.drawImage(0, 0, image);
        painter.end();
        image = rounded;
    }

    if (size) {
        *size = image.size();
    }
    {
        QMutexLocker lock(&mutex_);
        cache_.insert(key, new QImage(image), static_cast<int>(image.sizeInBytes() / 1024));
    }
    return image;
}

} // namespace lyric::ui
