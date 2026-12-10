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

class GuildStore;

// The guilds in the rail, in the store's order, and the one selected. GuildRail.qml shows them and
// says what the user picked.
class GuildRailModel : public QAbstractListModel {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Made by GuildRail")

    Q_PROPERTY(QString current READ current NOTIFY current_changed)

public:
    enum Role {
        ORIGIN = Qt::UserRole + 1,
        NAME,
        INITIALS,
        COLOR,
        UNREAD,
        MENTIONS,
        // Not loaded, or failed: shown faded.
        UNAVAILABLE,
        TIP,
    };

    explicit GuildRailModel(GuildStore& store, QObject* parent = nullptr);

    [[nodiscard]] int rowCount(const QModelIndex& parent = { }) const override;
    [[nodiscard]] QVariant data(const QModelIndex& index, int role) const override;
    [[nodiscard]] QHash<int, QByteArray> roleNames() const override;

    [[nodiscard]] const QString& current() const noexcept { return current_; }
    void set_current(const QString& origin);

    Q_INVOKABLE void choose(const QString& origin);
    Q_INVOKABLE void add();

    // `position` is in the view's coordinates.
    Q_INVOKABLE void request_menu(const QString& origin, QPointF position);

signals:
    void current_changed();
    void chosen(const QString& origin);
    void add_requested();
    void menu_requested(const QString& origin, QPointF position);

private:
    void update_guild(const QString& origin);
    [[nodiscard]] int row_of(const QString& origin) const;

    GuildStore& store_;
    QStringList origins_;
    QString current_;
};

// The column of guild icons on the left: each guild's initials on its color, a pill beside the
// selected guild (a short one beside guilds with unread messages), a badge for mentions, and a "+"
// at the end to join another guild.
class GuildRail : public QWidget {
    Q_OBJECT

public:
    using enum GuildRailModel::Role;

    static constexpr int WIDTH = 64;

    explicit GuildRail(GuildStore& store, QWidget* parent = nullptr);
    ~GuildRail() override;

    GuildRail(const GuildRail&) = delete;
    GuildRail& operator=(const GuildRail&) = delete;
    GuildRail(GuildRail&&) = delete;
    GuildRail& operator=(GuildRail&&) = delete;

    [[nodiscard]] QAbstractItemModel* model() const noexcept;

    // The selected guild's origin; empty when none is.
    [[nodiscard]] QString current_origin() const;
    void select(const QString& origin);

    // Like select, without guild_selected.
    void show_selected(const QString& origin);

    // Two letters for a guild's name: the first letters of its first two words.
    [[nodiscard]] static QString initials(const QString& name);

    // A stable color for a guild, from its ID.
    [[nodiscard]] static QColor color_for(const QString& key);

signals:
    void guild_selected(const QString& origin);
    void add_requested();

    // `position` is global.
    void menu_requested(const QString& origin, QPoint position);

protected:
    void changeEvent(QEvent* event) override;

private:
    GuildRailModel* model_ = nullptr;
    QQuickWidget* quick_ = nullptr;
};

// A guild's icon: its initials on its color, in a rounded rectangle. `font` gives the family; the
// size follows the icon's.
void paint_guild_icon(QPainter& painter, const QRectF& icon, const QColor& fill, const QString& initials, QFont font);

} // namespace binguschat::ui
