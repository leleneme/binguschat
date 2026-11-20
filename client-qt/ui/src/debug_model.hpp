// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include <QAbstractTableModel>
#include <QDateTime>
#include <QList>
#include <QPair>
#include <QString>

#include <optional>
#include <unordered_map>
#include <vector>

namespace binguschat::ui {

// One entry of the core's debug log, in Qt types.
struct DebugRecord {
    quint64 id = 0;
    QDateTime at;
    bool network = false;
    bool sent = false;
    QString kind;
    QString summary;
    std::optional<quint64> answers;
    QList<QPair<QString, QString>> metadata;
    QString raw;
};

// The records of one tab, oldest first, keeping at most MAX_ROWS.
class DebugModel : public QAbstractTableModel {
    Q_OBJECT

public:
    enum Column {
        DIRECTION,
        TIME,
        KIND,
        SUMMARY,
        COLUMN_COUNT,
    };

    static constexpr int MAX_ROWS = 5000;

    using QAbstractTableModel::QAbstractTableModel;

    void append(std::vector<DebugRecord> records);
    void clear();

    [[nodiscard]] const DebugRecord& record(int row) const;

    // Null when the record was dropped or cleared.
    [[nodiscard]] const DebugRecord* find(quint64 id) const;

    [[nodiscard]] int rowCount(const QModelIndex& parent = { }) const override;
    [[nodiscard]] int columnCount(const QModelIndex& parent = { }) const override;
    [[nodiscard]] QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
    [[nodiscard]] QVariant headerData(int section, Qt::Orientation orientation, int role = Qt::DisplayRole) const override;

private:
    std::vector<DebugRecord> records_;

    // Record ID to its position counted from the first record ever appended.
    std::unordered_map<quint64, std::size_t> positions_;
    std::size_t dropped_ = 0;
};

} // namespace binguschat::ui
