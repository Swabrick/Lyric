#include "SpectrumItem.hpp"

#include "PlayerController.hpp"

#include <QQuickWindow>
#include <QSGGeometry>
#include <QSGGeometryNode>
#include <QSGVertexColorMaterial>

#include <algorithm>
#include <array>
#include <cmath>
#include <random>

namespace lyric::ui {

namespace {

constexpr std::size_t kWindowFrames = 2048;
constexpr int kEngineRate = 48000;  // PlayerController prepares the engine for 48 kHz
constexpr int kStarCount = 90;
constexpr int kVerticesPerQuad = 6;

QColor mix(const QColor& a, const QColor& b, float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    return QColor::fromRgbF(a.redF() + (b.redF() - a.redF()) * t, a.greenF() + (b.greenF() - a.greenF()) * t,
                            a.blueF() + (b.blueF() - a.blueF()) * t, a.alphaF() + (b.alphaF() - a.alphaF()) * t);
}

/// Writes one axis-aligned quad as two triangles with a colour at the top and bottom edge.
QSGGeometry::ColoredPoint2D* putQuad(QSGGeometry::ColoredPoint2D* v, float x0, float y0, float x1, float y1,
                                     const QColor& top, const QColor& bottom) {
    auto set = [](QSGGeometry::ColoredPoint2D& p, float x, float y, const QColor& c) {
        const float a = static_cast<float>(c.alphaF());  // vertex colours are premultiplied
        p.set(x, y, static_cast<uchar>(c.redF() * a * 255.0f), static_cast<uchar>(c.greenF() * a * 255.0f),
              static_cast<uchar>(c.blueF() * a * 255.0f), static_cast<uchar>(a * 255.0f));
    };
    set(v[0], x0, y0, top);
    set(v[1], x1, y0, top);
    set(v[2], x0, y1, bottom);
    set(v[3], x1, y0, top);
    set(v[4], x1, y1, bottom);
    set(v[5], x0, y1, bottom);
    return v + kVerticesPerQuad;
}

} // namespace

SpectrumItem::SpectrumItem(QQuickItem* parent) : QQuickItem(parent) {
    setFlag(ItemHasContents, true);
    lyric::visual::SpectrumOptions options;
    options.fftSize = kWindowFrames;
    options.bandCount = 64;
    options.decay = 0.9;
    analyzer_ = std::make_unique<lyric::visual::SpectrumAnalyzer>(kEngineRate, options);
    clock_.start();
    seedStars();
}

SpectrumItem::~SpectrumItem() = default;

void SpectrumItem::seedStars() {
    std::mt19937 rng(12345);
    std::uniform_real_distribution<float> unit(0.0f, 1.0f);
    starField_.resize(kStarCount);
    for (Star& s : starField_) {
        s.angle = unit(rng) * 6.2831853f;
        s.radius = unit(rng);
        s.speed = 0.04f + unit(rng) * 0.10f;
        s.size = 1.0f + unit(rng) * 1.8f;
    }
}

void SpectrumItem::setSource(QObject* source) {
    if (source == source_) {
        return;
    }
    source_ = source;
    player_ = qobject_cast<PlayerController*>(source);
    emit sourceChanged();
}

void SpectrumItem::setActive(bool on) {
    if (on == active_) {
        return;
    }
    active_ = on;
    if (!on) {
        smoother_.reset();
        shown_.clear();
        analyzer_->reset();
    }
    emit activeChanged();
    update();
}

void SpectrumItem::setStyle(const QString& style) {
    if (style == style_) {
        return;
    }
    style_ = style;
    emit styleChanged();
    update();
}

void SpectrumItem::setBarCount(int count) {
    count = std::clamp(count, 4, 256);
    if (count == barCount_) {
        return;
    }
    barCount_ = count;
    emit barCountChanged();
}

void SpectrumItem::setColorLow(const QColor& c) {
    if (c == low_) {
        return;
    }
    low_ = c;
    emit colorsChanged();
}

void SpectrumItem::setColorHigh(const QColor& c) {
    if (c == high_) {
        return;
    }
    high_ = c;
    emit colorsChanged();
}

void SpectrumItem::setStars(bool on) {
    if (on == stars_) {
        return;
    }
    stars_ = on;
    emit starsChanged();
}

void SpectrumItem::itemChange(ItemChange change, const ItemChangeData& data) {
    if (change == ItemSceneChange) {
        connectWindow(data.window);
    }
    QQuickItem::itemChange(change, data);
}

void SpectrumItem::connectWindow(QQuickWindow* window) {
    QObject::disconnect(windowConnection_);
    if (window) {
        // Once per frame, right after animations: this paces the item at the display's refresh rate.
        windowConnection_ = connect(window, &QQuickWindow::afterAnimating, this, &SpectrumItem::step);
    }
}

void SpectrumItem::feed(const float* mono, std::size_t frames) {
    analyzer_->push(mono, frames, 1);
    const std::vector<float>& raw = analyzer_->update();
    const std::vector<float> fitted = lyric::visual::resampleBars(raw, static_cast<std::size_t>(barCount_));
    shown_ = smoother_.apply(fitted);

    double sum = 0.0;
    for (float v : shown_) {
        sum += v;
    }
    const double level = shown_.empty() ? 0.0 : std::clamp(sum / static_cast<double>(shown_.size()) * 1.6, 0.0, 1.0);
    if (std::abs(level - level_) > 0.01) {
        level_ = level;
        emit levelChanged();
    }
}

void SpectrumItem::step() {
    if (!active_ || !isVisible() || width() <= 0 || height() <= 0) {
        return;
    }
    std::array<float, kWindowFrames> samples{};
    if (player_ && player_->playing()) {
        player_->engine().copyRecentAudio(samples.data(), samples.size());
    }
    feed(samples.data(), samples.size());

    const qint64 now = clock_.elapsed();
    const float dt = static_cast<float>(std::clamp<qint64>(now - lastStepMs_, 1, 100)) / 1000.0f;
    lastStepMs_ = now;
    if (stars_) {
        const float boost = 0.4f + static_cast<float>(level_) * 3.0f;
        for (Star& s : starField_) {
            s.radius += s.speed * boost * dt;
            if (s.radius > 1.0f) {
                s.radius = 0.02f;
            }
        }
    }
    update();
}

QSGNode* SpectrumItem::updatePaintNode(QSGNode* old, UpdatePaintNodeData*) {
    auto* node = static_cast<QSGGeometryNode*>(old);
    if (width() <= 0 || height() <= 0 || (!active_ && !node)) {
        delete node;
        return nullptr;
    }

    const std::size_t bars = shown_.size();
    const int starQuads = stars_ ? kStarCount : 0;
    const bool mirror = style_ == QLatin1String("mirror");  // two quads per bar: above and below the middle line
    const bool strip = style_ == QLatin1String("strip");
    const int quadsPerBar = mirror ? 2 : 1;
    const int vertexCount = (static_cast<int>(bars) * quadsPerBar + starQuads) * kVerticesPerQuad;

    if (!node) {
        node = new QSGGeometryNode;
        auto* geometry = new QSGGeometry(QSGGeometry::defaultAttributes_ColoredPoint2D(), vertexCount);
        geometry->setDrawingMode(QSGGeometry::DrawTriangles);
        node->setGeometry(geometry);
        node->setFlag(QSGNode::OwnsGeometry);
        auto* material = new QSGVertexColorMaterial;
        material->setFlag(QSGMaterial::Blending);
        node->setMaterial(material);
        node->setFlag(QSGNode::OwnsMaterial);
    }
    QSGGeometry* geometry = node->geometry();
    if (geometry->vertexCount() != vertexCount) {
        geometry->allocate(vertexCount);
    }
    auto* v = geometry->vertexDataAsColoredPoint2D();

    const float w = static_cast<float>(width());
    const float h = static_cast<float>(height());

    // Stars first, so the bars draw over them.
    if (stars_) {
        const float cx = w * 0.5f;
        const float cy = h * 0.5f;
        for (const Star& s : starField_) {
            const float r = s.radius * s.radius;  // accelerate outwards
            const float x = cx + std::cos(s.angle) * r * w * 0.55f;
            const float y = cy + std::sin(s.angle) * r * h * 0.55f;
            const float size = s.size * (0.4f + r * 1.6f);
            QColor c = mix(high_, QColor(Qt::white), 0.5f);
            c.setAlphaF(std::clamp(0.15f + r * 0.8f, 0.0f, 0.9f) * (0.5f + static_cast<float>(level_) * 0.5f));
            v = putQuad(v, x, y, x + size, y + size, c, c);
        }
    }

    const float slot = bars > 0 ? w / static_cast<float>(bars) : w;
    const float gap = std::max(1.0f, slot * 0.28f);
    for (std::size_t i = 0; i < bars; ++i) {
        const float value = std::clamp(shown_[i], 0.0f, 1.0f);
        const float x0 = static_cast<float>(i) * slot + gap * 0.5f;
        const float x1 = static_cast<float>(i + 1) * slot - gap * 0.5f;
        QColor top = mix(low_, high_, value);
        QColor bottom = low_;
        if (strip) {
            const float half = std::max(0.5f, value * h * 0.5f);
            top.setAlphaF(0.55f);
            bottom.setAlphaF(0.55f);
            v = putQuad(v, x0, h * 0.5f - half, x1, h * 0.5f + half, top, top);
        } else if (mirror) {
            const float half = std::max(1.5f, value * h * 0.5f);
            v = putQuad(v, x0, h * 0.5f - half, x1, h * 0.5f, top, bottom);
            QColor reflect = bottom;
            QColor reflectEnd = top;
            reflect.setAlphaF(0.85f);
            reflectEnd.setAlphaF(0.85f);
            v = putQuad(v, x0, h * 0.5f, x1, h * 0.5f + half, reflect, reflectEnd);
        } else {
            const float barHeight = std::max(2.0f, value * h);
            v = putQuad(v, x0, h - barHeight, x1, h, top, bottom);
        }
    }

    node->markDirty(QSGNode::DirtyGeometry | QSGNode::DirtyMaterial);
    return node;
}

} // namespace lyric::ui
