#pragma once

#include <QAbstractListModel>
#include <QString>
#include <QUrl>
#include <QVector>

namespace lyric::ui {

/// The "Queue" list: the track that is playing (row 0) followed by what will
/// play next. Rows are rebuilt by PlayerController whenever the engine's
/// upcoming list changes.
class QueueModel : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int count READ rowCount NOTIFY countChanged)

public:
    enum Roles {
        TitleRole = Qt::UserRole + 1,
        ArtistRole,
        DurationTextRole,
        CoverRole,
        CurrentRole,
        EditableRole,
    };

    struct Item {
        QString title;
        QString artist;
        double durationSeconds = 0.0;
        QUrl cover;
        bool current = false;
        bool editable = false;  ///< waiting in the queue, so it can be removed or moved
    };

    explicit QueueModel(QObject* parent = nullptr);

    int rowCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    void setItems(QVector<Item> items);

    /// "3:45", or "1:02:07" for long tracks; empty if the length is unknown.
    static QString formatDuration(double seconds);

signals:
    void countChanged();

private:
    QVector<Item> items_;
};

} // namespace lyric::ui
