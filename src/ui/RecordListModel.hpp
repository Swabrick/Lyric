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
    /// Shows only the rows that contain this text (case-insensitive, in the title / artist /
    /// album / name / subtitle roles). Empty = all rows. This is how the search box narrows
    /// whatever list the current screen is showing.
    Q_PROPERTY(QString filterText READ filterText WRITE setFilterText NOTIFY filterTextChanged)

public:
    explicit RecordListModel(QStringList roles, QObject* parent = nullptr);

    int rowCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    /// Replaces every row; the current filter (if any) is applied to the new rows.
    void setRows(QVector<QVariantMap> rows);
    /// The rows being shown (after filtering). Row numbers in QML refer to these.
    const QVector<QVariantMap>& rows() const { return rows_; }
    /// How many rows there are before filtering.
    int unfilteredCount() const { return static_cast<int>(all_.size()); }

    QString filterText() const { return filterText_; }
    void setFilterText(const QString& text);
    /// True if `row` contains `needle` in one of the searched roles (an empty needle matches).
    static bool rowMatches(const QVariantMap& row, const QString& needle);

    /// One row as a map (empty if out of range). For QML code that needs a whole record.
    Q_INVOKABLE QVariantMap get(int row) const;
    /// The value of `role` in every row, in order (e.g. all "path"s).
    QVariantList column(const QString& role) const;

signals:
    void countChanged();
    void filterTextChanged();

private:
    void applyFilter();

    QStringList roles_;
    QVector<QVariantMap> all_;   ///< every row
    QVector<QVariantMap> rows_;  ///< the rows that pass the filter
    QString filterText_;
};

} // namespace lyric::ui
