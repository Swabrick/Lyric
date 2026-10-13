#include "CoverImageProvider.hpp"

#include "Lyric/core/MediaMetadata.hpp"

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

QImage CoverImageProvider::loadCover(const QString& filePath) {
    const auto art = lyric::core::readCoverArt(filePath.toLocal8Bit().toStdString());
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
