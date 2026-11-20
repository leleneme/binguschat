// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "debug_model.hpp"

#include <QApplication>
#include <QFont>
#include <QFontDatabase>
#include <QPalette>

#include <utility>

namespace binguschat::ui {

void DebugModel::append(std::vector<DebugRecord> records)
{
    if (records.empty()) {
        return;
    }

    int first = static_cast<int>(records_.size());
    beginInsertRows({ }, first, first + static_cast<int>(records.size()) - 1);

    for (auto& record : records) {
        positions_[record.id] = dropped_ + records_.size();
        records_.push_back(std::move(record));
    }

    endInsertRows();

    // The oldest go once there are too many.
    if (records_.size() > static_cast<std::size_t>(MAX_ROWS)) {
        int excess = static_cast<int>(records_.size()) - MAX_ROWS;
        beginRemoveRows({ }, 0, excess - 1);

        for (int row = 0; row < excess; ++row) {
            positions_.erase(records_[static_cast<std::size_t>(row)].id);
        }

        records_.erase(records_.begin(), records_.begin() + excess);
        dropped_ += static_cast<std::size_t>(excess);
        endRemoveRows();
    }
}

void DebugModel::clear()
{
    beginResetModel();
    dropped_ += records_.size();
    records_.clear();
    positions_.clear();
    endResetModel();
}

const DebugRecord& DebugModel::record(int row) const
{
    return records_.at(static_cast<std::size_t>(row));
}

const DebugRecord* DebugModel::find(quint64 id) const
{
    auto found = positions_.find(id);
    return found == positions_.end() ? nullptr : &records_[found->second - dropped_];
}

int DebugModel::rowCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : static_cast<int>(records_.size());
}

int DebugModel::columnCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : COLUMN_COUNT;
}

QVariant DebugModel::data(const QModelIndex& index, int role) const
{
    if (!index.isValid()) {
        return { };
    }

    const DebugRecord& entry = record(index.row());

    if (role == Qt::DisplayRole) {
        switch (index.column()) {
        case DIRECTION:
            return entry.sent ? QStringLiteral("→") : QStringLiteral("←");
        case TIME:
            return entry.at.toLocalTime().toString(QStringLiteral("HH:mm:ss.zzz"));
        case KIND:
            return entry.kind;
        case SUMMARY:
            return entry.summary;
        default:
            return { };
        }
    }

    if (role == Qt::ToolTipRole && index.column() == DIRECTION) {
        return entry.sent ? tr("Sent") : tr("Received");
    }

    // Sent arrows in the accent color, so the two directions tell apart at a glance.
    if (role == Qt::ForegroundRole && index.column() == DIRECTION && entry.sent) {
        return QApplication::palette().color(QPalette::Highlight);
    }

    if (role == Qt::FontRole && index.column() == DIRECTION) {
        QFont font = QApplication::font();
        font.setBold(true);
        return font;
    }

    if (role == Qt::FontRole && index.column() == TIME) {
        return QFontDatabase::systemFont(QFontDatabase::FixedFont);
    }

    if (role == Qt::TextAlignmentRole && index.column() == DIRECTION) {
        return Qt::AlignCenter;
    }

    return { };
}

QVariant DebugModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (orientation != Qt::Horizontal || role != Qt::DisplayRole) {
        return { };
    }

    switch (section) {
    case DIRECTION:
        return QString { };
    case TIME:
        return tr("Time");
    case KIND:
        return tr("Kind");
    case SUMMARY:
        return tr("Message");
    default:
        return { };
    }
}

} // namespace binguschat::ui
