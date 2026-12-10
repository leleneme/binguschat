// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include <QAbstractListModel>
#include <QColor>
#include <QPointF>
#include <QWidget>
#include <QtQmlIntegration>

class QQuickWidget;

namespace binguschat::ui {

// The tabs, in the order they are shown, each with the object it stands for.
class TabRows : public QAbstractListModel {
    Q_OBJECT

public:
    enum Role {
        TITLE = Qt::UserRole + 1,
        TIP,

        // The tab's guild, for its icon: empty initials for none.
        INITIALS,
        COLOR,
        FADED,
    };

    struct Tab {
        QObject* data = nullptr;
        QString title;
        QString tip;
        QString initials;
        QColor color;
        bool faded = false;
    };

    using QAbstractListModel::QAbstractListModel;

    [[nodiscard]] int rowCount(const QModelIndex& parent = { }) const override;
    [[nodiscard]] QVariant data(const QModelIndex& index, int role) const override;
    [[nodiscard]] QHash<int, QByteArray> roleNames() const override;

    [[nodiscard]] const QList<Tab>& tabs() const noexcept { return tabs_; }
    void append(const Tab& tab);
    void remove(int index);
    void set(int index, const Tab& tab);
    void move(int from, int to);

private:
    QList<Tab> tabs_;
};

// The header across the messages: back and forward, the tabs and a new one, then the channel's
// pins, the member list's toggle and search. Drawn by TabHeader.qml.
class TabStrip : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Made by TabHeader")

    Q_PROPERTY(QAbstractItemModel* rows READ rows CONSTANT)
    Q_PROPERTY(int current READ current NOTIFY current_changed)
    Q_PROPERTY(bool closable READ closable NOTIFY closable_changed)
    Q_PROPERTY(bool can_go_back READ can_go_back NOTIFY history_changed)
    Q_PROPERTY(bool can_go_forward READ can_go_forward NOTIFY history_changed)
    Q_PROPERTY(bool pins_available READ pins_available NOTIFY tools_changed)
    Q_PROPERTY(bool members_shown READ members_shown NOTIFY tools_changed)
    Q_PROPERTY(QString search_hint READ search_hint NOTIFY tools_changed)
    Q_PROPERTY(QString search_text READ search_text WRITE set_search_text NOTIFY search_text_changed)
    Q_PROPERTY(QPointF pins_corner READ pins_corner WRITE set_pins_corner NOTIFY pins_corner_changed)

public:
    explicit TabStrip(QObject* parent = nullptr);

    [[nodiscard]] QAbstractItemModel* rows() const noexcept;

    [[nodiscard]] int count() const;
    [[nodiscard]] QObject* data(int index) const;
    [[nodiscard]] QString title(int index) const;

    // Adds a tab at the end, without changing the current one.
    void add(QObject* data, const QString& title);
    void remove(int index);
    void set(int index, const QString& title, const QString& tip, const QString& initials, const QColor& color, bool faded);

    [[nodiscard]] int current() const noexcept { return current_; }

    // Shows the tab, as `current_changed` says; `quietly` without saying it.
    Q_INVOKABLE void select(int index);
    void select_quietly(int index);

    // Only with more than one tab.
    [[nodiscard]] bool closable() const;
    Q_INVOKABLE void close(int index);
    Q_INVOKABLE void move(int from, int to);

    [[nodiscard]] bool can_go_back() const noexcept { return can_go_back_; }
    [[nodiscard]] bool can_go_forward() const noexcept { return can_go_forward_; }
    void set_history(bool back, bool forward);

    [[nodiscard]] bool pins_available() const noexcept { return pins_available_; }
    void set_pins_available(bool available);
    [[nodiscard]] bool members_shown() const noexcept { return members_shown_; }
    void set_members_shown(bool shown);
    [[nodiscard]] const QString& search_hint() const noexcept { return search_hint_; }
    void set_search_hint(const QString& hint);

    [[nodiscard]] const QString& search_text() const noexcept { return search_text_; }
    void set_search_text(const QString& text);

    // The pins button's bottom right, in the view's coordinates, for the pins' popup.
    [[nodiscard]] QPointF pins_corner() const noexcept { return pins_corner_; }
    void set_pins_corner(QPointF corner);

    Q_INVOKABLE void open_pins();

signals:
    void current_changed();
    void closable_changed();
    void history_changed();
    void tools_changed();
    void search_text_changed();
    void pins_corner_changed();

    void selected(int index);
    void close_requested(int index);
    void moved();

    void new_tab_requested();
    void back_requested();
    void forward_requested();
    void pins_requested();
    void members_toggled();
    void search_requested();
    void search_closed();

    // The search field takes the keyboard.
    void search_focus_requested();

private:
    TabRows* rows_ = nullptr;
    int current_ = -1;
    bool can_go_back_ = false;
    bool can_go_forward_ = false;
    bool pins_available_ = false;
    bool members_shown_ = true;
    QString search_hint_;
    QString search_text_;
    QPointF pins_corner_;
};

// Hosts TabHeader.qml.
class TabHeader : public QWidget {
    Q_OBJECT

public:
    explicit TabHeader(QWidget* parent = nullptr);
    ~TabHeader() override;

    TabHeader(const TabHeader&) = delete;
    TabHeader& operator=(const TabHeader&) = delete;
    TabHeader(TabHeader&&) = delete;
    TabHeader& operator=(TabHeader&&) = delete;

    [[nodiscard]] TabStrip* strip() const noexcept;

    [[nodiscard]] QPoint global(QPointF position) const;

protected:
    void changeEvent(QEvent* event) override;

private:
    TabStrip* strip_ = nullptr;
    QQuickWidget* quick_ = nullptr;
};

} // namespace binguschat::ui
