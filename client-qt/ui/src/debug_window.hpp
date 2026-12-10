// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include "debug_model.hpp"

#include <QObject>
#include <QVariantMap>
#include <QtQmlIntegration>

class QAbstractItemModel;
class QQuickView;
class QSortFilterProxyModel;
class QTimer;
class QWindow;

namespace binguschat::ui {

class Bridge;

// A developer console for what the client sends and receives: network traffic in one tab, the UI's
// commands and the core's events in the other, each with the details of the chosen record. A window
// of its own (DebugConsole.qml), shown and hidden with F12.
class DebugWindow : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Made by MainWindow")

    Q_PROPERTY(QAbstractItemModel* network READ network CONSTANT)
    Q_PROPERTY(QAbstractItemModel* core READ core CONSTANT)

    // 0 for network, 1 for core.
    Q_PROPERTY(int tab READ tab WRITE set_tab NOTIFY tab_changed)
    Q_PROPERTY(QString filter READ filter WRITE set_filter NOTIFY filter_changed)

    // The chosen record of the tab, by its record_id; empty for none.
    Q_PROPERTY(QString chosen READ chosen NOTIFY details_changed)

    // title, fields (a list of { name, value }) and raw; empty with nothing chosen.
    Q_PROPERTY(QVariantMap details READ details NOTIFY details_changed)

public:
    explicit DebugWindow(Bridge& bridge, QObject* parent = nullptr);
    ~DebugWindow() override;

    DebugWindow(const DebugWindow&) = delete;
    DebugWindow& operator=(const DebugWindow&) = delete;
    DebugWindow(DebugWindow&&) = delete;
    DebugWindow& operator=(DebugWindow&&) = delete;

    [[nodiscard]] QAbstractItemModel* network() const noexcept;
    [[nodiscard]] QAbstractItemModel* core() const noexcept;

    [[nodiscard]] int tab() const noexcept { return tab_; }
    void set_tab(int tab);

    [[nodiscard]] const QString& filter() const noexcept { return filter_text_; }
    void set_filter(const QString& text);

    [[nodiscard]] QString chosen() const;
    [[nodiscard]] QVariantMap details() const;

    [[nodiscard]] QWindow* window() const;

    // Fetches what the core recorded since the last fetch. Runs on a timer while the window is shown.
    void refresh();

    Q_INVOKABLE void toggle();

    // `row` is a row of the tab's list as shown.
    Q_INVOKABLE void choose(int row);
    Q_INVOKABLE void close_details();

    // Only what is shown; the core keeps its own log, and new records keep coming.
    Q_INVOKABLE void clear();

signals:
    void tab_changed();
    void filter_changed();
    void details_changed();

private:
    struct Tab {
        DebugModel* model = nullptr;
        QSortFilterProxyModel* shown = nullptr;
        quint64 chosen = 0;
    };

    void opened(bool open);
    [[nodiscard]] const Tab& current() const;

    Bridge& bridge_;
    quint64 last_id_ = 0;
    Tab network_;
    Tab core_;
    int tab_ = 0;
    QString filter_text_;
    QTimer* timer_ = nullptr;
    QQuickView* view_ = nullptr;
};

} // namespace binguschat::ui
