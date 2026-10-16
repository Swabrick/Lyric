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

void RecordListModel::setRows(QVector<QVariantMap> rows) {
    const int before = static_cast<int>(rows_.size());
    beginResetModel();
    rows_ = std::move(rows);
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
