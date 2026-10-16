#pragma once

#include <QAbstractListModel>
#include <QStringList>
#include <QVariantMap>
#include <QVector>

namespace lyric::ui {

/// A list model whose rows are plain key/value records and whose roles are
/// the keys, named at construction ("title", "artist", ...). One class serves
/// every list in the library screens, so a new list needs no new C++.
class RecordListModel : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int count READ rowCount NOTIFY countChanged)

public:
    explicit RecordListModel(QStringList roles, QObject* parent = nullptr);

    int rowCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    void setRows(QVector<QVariantMap> rows);
    const QVector<QVariantMap>& rows() const { return rows_; }

    /// One row as a map (empty if out of range). For QML code that needs a whole record.
    Q_INVOKABLE QVariantMap get(int row) const;
    /// The value of `role` in every row, in order (e.g. all "path"s).
    QVariantList column(const QString& role) const;

signals:
    void countChanged();

private:
    QStringList roles_;
    QVector<QVariantMap> rows_;
};

} // namespace lyric::ui
