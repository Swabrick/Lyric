#pragma once

#include <QColor>
#include <QElapsedTimer>
#include <QPointer>
#include <QQuickItem>
#include <QtQml/qqmlregistration.h>

#include "Lyric/visual/BarResampler.hpp"
#include "Lyric/visual/SpectrumAnalyzer.hpp"

#include <memory>
#include <vector>

namespace lyric::ui {

class PlayerController;

/// A live audio spectrum drawn on the GPU: the scene graph gets one coloured
/// triangle mesh per frame (no shaders of our own, no images).
///
/// Every frame it copies the audio that is audible right now from the engine,
/// runs it through the FFT analyser, smooths the bars and rebuilds the mesh.
/// It only works while `active` and visible, so an idle app costs nothing.
///
/// Styles: "bars" (cava-style, rising from the bottom), "mirror" (bars grow
/// both ways from the middle line) and "strip" (a thin mirrored line, used
/// along the bottom of the player card). `stars` adds a starfield that flies
/// outwards faster when the music is loud.
class SpectrumItem : public QQuickItem {
    Q_OBJECT
    QML_ELEMENT

    Q_PROPERTY(QObject* source READ source WRITE setSource NOTIFY sourceChanged)  // the PlayerController
    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY activeChanged)
    Q_PROPERTY(QString style READ style WRITE setStyle NOTIFY styleChanged)
    Q_PROPERTY(int barCount READ barCount WRITE setBarCount NOTIFY barCountChanged)
    Q_PROPERTY(QColor colorLow READ colorLow WRITE setColorLow NOTIFY colorsChanged)
    Q_PROPERTY(QColor colorHigh READ colorHigh WRITE setColorHigh NOTIFY colorsChanged)
    Q_PROPERTY(bool stars READ stars WRITE setStars NOTIFY starsChanged)
    Q_PROPERTY(double level READ level NOTIFY levelChanged)  // overall loudness 0..1, for glows in QML

public:
    explicit SpectrumItem(QQuickItem* parent = nullptr);
    ~SpectrumItem() override;

    QObject* source() const { return source_; }
    void setSource(QObject* source);
    bool active() const { return active_; }
    void setActive(bool on);
    QString style() const { return style_; }
    void setStyle(const QString& style);
    int barCount() const { return barCount_; }
    void setBarCount(int count);
    QColor colorLow() const { return low_; }
    void setColorLow(const QColor& c);
    QColor colorHigh() const { return high_; }
    void setColorHigh(const QColor& c);
    bool stars() const { return stars_; }
    void setStars(bool on);
    double level() const { return level_; }

    /// The smoothed bars the last frame was built from (0..1), for tests.
    const std::vector<float>& displayedBars() const { return shown_; }
    /// Feeds one analysis step with audio the caller supplies (tests, and step()).
    void feed(const float* mono, std::size_t frames);

signals:
    void sourceChanged();
    void activeChanged();
    void styleChanged();
    void barCountChanged();
    void colorsChanged();
    void starsChanged();
    void levelChanged();

protected:
    QSGNode* updatePaintNode(QSGNode* old, UpdatePaintNodeData*) override;
    void itemChange(ItemChange change, const ItemChangeData& data) override;

private:
    struct Star {
        float angle = 0.0f;
        float radius = 0.0f;
        float speed = 0.0f;
        float size = 1.0f;
    };

    void step();
    void connectWindow(QQuickWindow* window);
    void seedStars();

    QPointer<QObject> source_;
    PlayerController* player_ = nullptr;
    bool active_ = true;
    QString style_ = QStringLiteral("bars");
    int barCount_ = 56;
    QColor low_ = QColor(QStringLiteral("#B9774A"));
    QColor high_ = QColor(QStringLiteral("#F8E3CF"));
    bool stars_ = false;
    double level_ = 0.0;

    std::unique_ptr<lyric::visual::SpectrumAnalyzer> analyzer_;
    lyric::visual::BarSmoother smoother_{0.22f};
    std::vector<float> shown_;
    std::vector<Star> starField_;
    QElapsedTimer clock_;
    qint64 lastStepMs_ = 0;
    QMetaObject::Connection windowConnection_;
};

} // namespace lyric::ui
