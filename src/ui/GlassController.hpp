#pragma once

#include <QObject>
#include <QPointer>
#include <QQuickWindow>
#include <QString>
#include <QStringList>

#include "GlassPolicy.hpp"

namespace lyric::ui {

/// The window's material: on Windows 11 the Mica or Acrylic backdrop behind
/// translucent panels, plus a dark title bar on any Windows 10/11. Everything
/// is checked at run time against the real Windows build; where a material is
/// not available the app stays solid and nothing else changes. On other
/// platforms this class does nothing.
class GlassController : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString mode READ mode WRITE setMode NOTIFY modeChanged)           // solid | mica | acrylic
    Q_PROPERTY(bool active READ active NOTIFY modeChanged)                          // a translucent material is in use
    Q_PROPERTY(QStringList availableModes READ availableModes CONSTANT)
    Q_PROPERTY(bool supported READ supported CONSTANT)                              // any material at all
    Q_PROPERTY(bool blurAvailable READ blurAvailable CONSTANT)                      // MultiEffect (Qt >= 6.5) can be used
    Q_PROPERTY(QString platformNote READ platformNote CONSTANT)                     // what is in use, for the Settings page

public:
    /// `buildNumber` is overridable for tests; 0 = detect the real one.
    explicit GlassController(unsigned buildNumber = 0, QObject* parent = nullptr);

    /// Call once the window exists.
    void attach(QQuickWindow* window);

    QString mode() const { return mode_; }
    void setMode(const QString& requested);
    bool active() const { return mode_ != QLatin1String("solid"); }
    QStringList availableModes() const { return availableGlassModes(caps_); }
    bool supported() const { return caps_.any(); }
    static bool blurAvailable();
    QString platformNote() const;
    const GlassCapabilities& capabilities() const { return caps_; }

    /// The Windows build number (0 off Windows).
    static unsigned detectBuildNumber();

signals:
    void modeChanged();

private:
    void apply();

    GlassCapabilities caps_;
    unsigned build_ = 0;
    QString mode_ = QStringLiteral("solid");
    QPointer<QQuickWindow> window_;
};

} // namespace lyric::ui
