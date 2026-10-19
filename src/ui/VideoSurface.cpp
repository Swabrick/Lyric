#include "VideoSurface.hpp"

#include "VideoController.hpp"

#include <QQuickWindow>

namespace lyric::ui {

VideoSurface::VideoSurface(QQuickItem* parent) : QQuickItem(parent) {
    // Items moved by layout changes above us do not tell us; a slow poll catches them.
    syncTimer_.setInterval(120);
    connect(&syncTimer_, &QTimer::timeout, this, &VideoSurface::sync);
}

VideoSurface::~VideoSurface() {
    if (native_) {
        if (auto* c = qobject_cast<VideoController*>(controller_.data())) {
            c->attachSurface(0);
        }
        native_->destroy();
        delete native_;
    }
}

void VideoSurface::setController(QObject* controller) {
    if (controller == controller_) {
        return;
    }
    controller_ = controller;
    emit controllerChanged();
    if (native_) {
        if (auto* c = qobject_cast<VideoController*>(controller_.data())) {
            c->attachSurface(static_cast<quintptr>(native_->winId()));
        }
    }
}

QRectF VideoSurface::screenRect() const {
    if (!window()) {
        return {};
    }
    const QPointF topLeft = mapToGlobal(QPointF(0, 0));
    return QRectF(topLeft, QSizeF(width(), height()));
}

void VideoSurface::itemChange(ItemChange change, const ItemChangeData& data) {
    if (change == ItemSceneChange || change == ItemVisibleHasChanged) {
        if (window() && isVisible()) {
            ensureWindow();
            syncTimer_.start();
        } else {
            syncTimer_.stop();
            if (native_) {
                native_->hide();
            }
        }
    }
    QQuickItem::itemChange(change, data);
}

void VideoSurface::geometryChange(const QRectF& newGeometry, const QRectF& oldGeometry) {
    QQuickItem::geometryChange(newGeometry, oldGeometry);
    sync();
}

void VideoSurface::ensureWindow() {
    if (native_ || !window()) {
        return;
    }
    native_ = new QWindow;
    native_->setFlags(Qt::FramelessWindowHint);
    native_->setParent(window());  // a native child window: the player draws into it
    native_->create();
    sync();
    native_->show();
    emit readyChanged();
    if (auto* c = qobject_cast<VideoController*>(controller_.data())) {
        c->attachSurface(static_cast<quintptr>(native_->winId()));
    }
}

void VideoSurface::sync() {
    if (!native_ || !window()) {
        return;
    }
    const QPointF topLeft = mapToScene(QPointF(0, 0));
    const QRect wanted(qRound(topLeft.x()), qRound(topLeft.y()), qMax(1, qRound(width())), qMax(1, qRound(height())));
    if (native_->geometry() != wanted) {
        native_->setGeometry(wanted);
    }
    if (isVisible() && !native_->isVisible()) {
        native_->show();
    }
}

} // namespace lyric::ui
