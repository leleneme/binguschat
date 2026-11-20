// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include "debug_model.hpp"

#include <QWidget>

#include <vector>

class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QSortFilterProxyModel;
class QTableView;
class QTabWidget;
class QTimer;
class QTreeWidget;

namespace binguschat::ui {

class Bridge;

// One tab of the debug window: the list of messages, and a details panel for the selected one
// (metadata, then the raw data).
class DebugTab : public QWidget {
    Q_OBJECT

public:
    explicit DebugTab(QWidget* parent = nullptr);

    [[nodiscard]] DebugModel& model() noexcept;
    [[nodiscard]] QTableView* view() const noexcept;

    void set_filter(const QString& text);

    // Adds new records, following them if the list was scrolled to the bottom.
    void append(std::vector<DebugRecord> records);
    void clear();

    [[nodiscard]] bool details_shown() const;
    [[nodiscard]] QString details_raw() const;
    [[nodiscard]] QStringList details_fields() const;

private:
    void show_details(const QModelIndex& index);
    void hide_details();

    DebugModel* model_ = nullptr;
    QSortFilterProxyModel* filter_ = nullptr;
    QTableView* view_ = nullptr;
    QWidget* details_ = nullptr;
    QLabel* title_ = nullptr;
    QTreeWidget* metadata_ = nullptr;
    QPlainTextEdit* raw_ = nullptr;
};

// A developer console for what the client sends and receives: network traffic in one tab, the UI's
// commands and the core's events in the other. A window of its own, shown and hidden with F12.
class DebugWindow : public QWidget {
    Q_OBJECT

public:
    explicit DebugWindow(Bridge& bridge, QWidget* parent = nullptr);

    [[nodiscard]] DebugTab* network() const noexcept;
    [[nodiscard]] DebugTab* core() const noexcept;

    // Fetches what the core recorded since the last fetch. Runs on a timer while the window is shown.
    void refresh();

    void toggle();

protected:
    void showEvent(QShowEvent* event) override;
    void hideEvent(QHideEvent* event) override;

private:
    void clear();

    Bridge& bridge_;
    quint64 last_id_ = 0;
    QTabWidget* tabs_ = nullptr;
    DebugTab* network_ = nullptr;
    DebugTab* core_ = nullptr;
    QLineEdit* filter_ = nullptr;
    QTimer* timer_ = nullptr;
};

} // namespace binguschat::ui
