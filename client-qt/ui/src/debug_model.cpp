// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "debug_model.hpp"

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

QVariant DebugModel::data(const QModelIndex& index, int role) const
{
    if (!index.isValid()) {
        return { };
    }

    const DebugRecord& entry = record(index.row());

    switch (role) {
    case RECORD_ID:
        return QString::number(entry.id);
    case SENT:
        return entry.sent;
    case TIME:
        return entry.at.toLocalTime().toString(QStringLiteral("HH:mm:ss.zzz"));
    case KIND:
        return entry.kind;
    case SUMMARY:
        return entry.summary;
    case TEXT:
        return entry.kind + QLatin1Char { ' ' } + entry.summary;
    default:
        return { };
    }
}

QHash<int, QByteArray> DebugModel::roleNames() const
{
    return {
        { RECORD_ID, "record_id" },
        { SENT, "sent" },
        { TIME, "time" },
        { KIND, "kind" },
        { SUMMARY, "summary" },
    };
}

} // namespace binguschat::ui
