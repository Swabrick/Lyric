#pragma once

#include <QPointer>
#include <QQuickItem>
#include <QTimer>
#include <QWindow>
#include <QtQml/qqmlregistration.h>

namespace lyric::ui {

class VideoController;

/// A rectangle of the video page that is backed by a real native child window.
/// The video player draws straight into that window (that is what keeps the
/// frames on the GPU), so Qt Quick cannot draw above it: the controls live in
/// a separate transparent window (VideoOverlay.qml) instead.
class VideoSurface : public QQuickItem {
    Q_OBJECT
    QML_ELEMENT

    Q_PROPERTY(QObject* controller READ controller WRITE setController NOTIFY controllerChanged)
    Q_PROPERTY(bool ready READ ready NOTIFY readyChanged)  // the native window exists

public:
    explicit VideoSurface(QQuickItem* parent = nullptr);
    ~VideoSurface() override;

    QObject* controller() const { return controller_; }
    void setController(QObject* controller);
    bool ready() const { return native_ != nullptr; }

    /// The rectangle of this item in screen coordinates (for the overlay window).
    Q_INVOKABLE QRectF screenRect() const;

signals:
    void controllerChanged();
    void readyChanged();

protected:
    void itemChange(ItemChange change, const ItemChangeData& data) override;
    void geometryChange(const QRectF& newGeometry, const QRectF& oldGeometry) override;

private:
    void ensureWindow();
    void sync();

    QPointer<QObject> controller_;
    QWindow* native_ = nullptr;
    QTimer syncTimer_;
};

} // namespace lyric::ui
