#pragma once

#include <QAbstractListModel>
#include <QString>
#include <QVector>

#include "Lyric/core/Lyrics.hpp"

namespace lyric::ui {

/// The lines of the current track's lyrics, for the lyrics view. Which line is
/// current is PlayerController::lyricIndex, not part of the model, so the
/// highlight moves without touching the rows.
class LyricsModel : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(bool synced READ synced NOTIFY changed)
    Q_PROPERTY(bool hasLyrics READ hasLyrics NOTIFY changed)

public:
    enum Roles { TextRole = Qt::UserRole + 1, TimeRole };

    explicit LyricsModel(QObject* parent = nullptr);

    int rowCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    bool synced() const { return lyrics_.synced; }
    bool hasLyrics() const { return !lyrics_.lines.empty(); }
    const lyric::core::Lyrics& lyrics() const { return lyrics_; }

    void setLyrics(lyric::core::Lyrics lyrics);
    void clear();

signals:
    void changed();

private:
    lyric::core::Lyrics lyrics_;
};

} // namespace lyric::ui
