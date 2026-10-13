#include "LyricsModel.hpp"

namespace lyric::ui {

LyricsModel::LyricsModel(QObject* parent) : QAbstractListModel(parent) {}

int LyricsModel::rowCount(const QModelIndex& parent) const {
    return parent.isValid() ? 0 : static_cast<int>(lyrics_.lines.size());
}

QVariant LyricsModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() < 0 || static_cast<std::size_t>(index.row()) >= lyrics_.lines.size()) {
        return {};
    }
    const auto& line = lyrics_.lines[static_cast<std::size_t>(index.row())];
    switch (role) {
        case TextRole: return QString::fromStdString(line.text);  // lyric text is UTF-8
        case TimeRole: return line.timeSeconds;
        default: return {};
    }
}

QHash<int, QByteArray> LyricsModel::roleNames() const {
    return {{TextRole, "text"}, {TimeRole, "time"}};
}

void LyricsModel::setLyrics(lyric::core::Lyrics lyrics) {
    beginResetModel();
    lyrics_ = std::move(lyrics);
    endResetModel();
    emit changed();
}

void LyricsModel::clear() {
    if (lyrics_.lines.empty() && !lyrics_.synced) {
        return;
    }
    beginResetModel();
    lyrics_ = {};
    endResetModel();
    emit changed();
}

} // namespace lyric::ui
