#include "QueueModel.hpp"

#include <cmath>

namespace lyric::ui {

QueueModel::QueueModel(QObject* parent) : QAbstractListModel(parent) {}

int QueueModel::rowCount(const QModelIndex& parent) const {
    return parent.isValid() ? 0 : static_cast<int>(items_.size());
}

QVariant QueueModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= items_.size()) {
        return {};
    }
    const Item& item = items_[index.row()];
    switch (role) {
        case TitleRole: return item.title;
        case ArtistRole: return item.artist;
        case DurationTextRole: return formatDuration(item.durationSeconds);
        case CoverRole: return item.cover;
        case CurrentRole: return item.current;
        case EditableRole: return item.editable;
        case PlayedRole: return item.played;
        default: return {};
    }
}

QHash<int, QByteArray> QueueModel::roleNames() const {
    return {
        {TitleRole, "title"},
        {ArtistRole, "artist"},
        {DurationTextRole, "durationText"},
        {CoverRole, "cover"},
        {CurrentRole, "current"},
        {EditableRole, "editable"},
        {PlayedRole, "played"},
    };
}

void QueueModel::setItems(QVector<Item> items) {
    const int before = static_cast<int>(items_.size());
    beginResetModel();
    items_ = std::move(items);
    currentRow_ = 0;
    for (int i = 0; i < items_.size(); ++i) {
        if (items_[i].current) {
            currentRow_ = i;
            break;
        }
    }
    endResetModel();
    if (before != items_.size()) {
        emit countChanged();
    }
    emit itemsReset();
}

QString QueueModel::formatDuration(double seconds) {
    if (!(seconds > 0.0)) {
        return {};
    }
    const long total = std::lround(seconds);
    const long h = total / 3600;
    const long m = (total % 3600) / 60;
    const long s = total % 60;
    if (h > 0) {
        return QStringLiteral("%1:%2:%3").arg(h).arg(m, 2, 10, QLatin1Char('0')).arg(s, 2, 10, QLatin1Char('0'));
    }
    return QStringLiteral("%1:%2").arg(m).arg(s, 2, 10, QLatin1Char('0'));
}

} // namespace lyric::ui
