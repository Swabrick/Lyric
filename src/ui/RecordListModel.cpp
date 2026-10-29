#include "RecordListModel.hpp"

namespace lyric::ui {

RecordListModel::RecordListModel(QStringList roles, QObject* parent)
    : QAbstractListModel(parent), roles_(std::move(roles)) {}

int RecordListModel::rowCount(const QModelIndex& parent) const {
    return parent.isValid() ? 0 : static_cast<int>(rows_.size());
}

QVariant RecordListModel::data(const QModelIndex& index, int role) const {
    const int key = role - Qt::UserRole - 1;
    if (!index.isValid() || index.row() < 0 || index.row() >= rows_.size() || key < 0 || key >= roles_.size()) {
        return {};
    }
    return rows_[index.row()].value(roles_[key]);
}

QHash<int, QByteArray> RecordListModel::roleNames() const {
    QHash<int, QByteArray> names;
    for (int i = 0; i < roles_.size(); ++i) {
        names.insert(Qt::UserRole + 1 + i, roles_[i].toUtf8());
    }
    return names;
}

bool RecordListModel::rowMatches(const QVariantMap& row, const QString& needle) {
    if (needle.isEmpty()) {
        return true;
    }
    static const QStringList kSearched = {QStringLiteral("title"), QStringLiteral("artist"), QStringLiteral("album"),
                                          QStringLiteral("name"), QStringLiteral("subtitle")};
    for (const QString& role : kSearched) {
        const auto it = row.constFind(role);
        if (it != row.constEnd() && it->toString().contains(needle, Qt::CaseInsensitive)) {
            return true;
        }
    }
    return false;
}

void RecordListModel::applyFilter() {
    const QString needle = filterText_.trimmed();
    QVector<QVariantMap> shown;
    if (needle.isEmpty()) {
        shown = all_;
    } else {
        for (const QVariantMap& row : std::as_const(all_)) {
            if (rowMatches(row, needle)) {
                shown.push_back(row);
            }
        }
    }
    if (shown == rows_) {
        return;  // nothing visible changed: do not reset the views (they would lose their scroll position)
    }
    const int before = static_cast<int>(rows_.size());
    beginResetModel();
    rows_ = std::move(shown);
    endResetModel();
    if (before != rows_.size()) {
        emit countChanged();
    }
}

void RecordListModel::setFilterText(const QString& text) {
    if (text == filterText_) {
        return;
    }
    filterText_ = text;
    applyFilter();
    emit filterTextChanged();
}

void RecordListModel::setRows(QVector<QVariantMap> rows) {
    all_ = std::move(rows);
    // A new set of rows always resets the views, as before (even if the visible rows look equal).
    const QString needle = filterText_.trimmed();
    QVector<QVariantMap> shown;
    if (needle.isEmpty()) {
        shown = all_;
    } else {
        for (const QVariantMap& row : std::as_const(all_)) {
            if (rowMatches(row, needle)) {
                shown.push_back(row);
            }
        }
    }
    const int before = static_cast<int>(rows_.size());
    beginResetModel();
    rows_ = std::move(shown);
    endResetModel();
    if (before != rows_.size()) {
        emit countChanged();
    }
}

QVariantMap RecordListModel::get(int row) const {
    return row >= 0 && row < rows_.size() ? rows_[row] : QVariantMap();
}

QVariantList RecordListModel::column(const QString& role) const {
    QVariantList out;
    out.reserve(rows_.size());
    for (const QVariantMap& row : rows_) {
        out << row.value(role);
    }
    return out;
}

} // namespace lyric::ui
