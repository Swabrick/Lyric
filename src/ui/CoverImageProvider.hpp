#pragma once

#include <QCache>
#include <QImage>
#include <QMutex>
#include <QQuickImageProvider>
#include <QString>

namespace lyric::ui {

/// Serves artwork to QML as  image://cover/<percent-encoded file path>.
/// The picture is read from the audio file's tags (or a cover.jpg beside it)
/// on Qt's image-loading thread, scaled to the size QML asks for, and cached.
class CoverImageProvider : public QQuickImageProvider {
public:
    CoverImageProvider();

    QImage requestImage(const QString& id, QSize* size, const QSize& requestedSize) override;

    /// Tells the provider which picture file belongs to a streamed song ("yt://<id>"): such a song
    /// has no file with tags to read the artwork from. Safe to call from any thread.
    static void setExternalCover(const QString& address, const QString& imageFile);

    /// Where the picture at a web address is kept on disk once fetched (the same place for every caller).
    static QString cachedThumbPath(const QString& url);

    /// The image: URL for a track, as understood by this provider.
    /// `roundPercent` rounds the corners (as a percentage of the shorter side,
    /// so the look is the same at any size); 0 leaves them square. When QML
    /// supplies a sourceSize the picture is also centre-cropped to exactly it.
    static QString urlForPath(const QString& filePath, int roundPercent = 0);

    /// Reads and decodes a track's artwork at full size (null if it has none).
    static QImage loadCover(const QString& filePath);

private:
    QMutex mutex_;
    QCache<QString, QImage> cache_{64 * 1024};  // cost = kilobytes, so a 64 MB budget
};

} // namespace lyric::ui
