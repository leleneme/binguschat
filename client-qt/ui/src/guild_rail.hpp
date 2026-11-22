// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include <QColor>
#include <QListView>
#include <QStyledItemDelegate>

class QStandardItem;
class QStandardItemModel;

namespace binguschat::ui {

class GuildStore;

// The column of guild icons on the left: rounded rectangles with the guild's initials, a pill
// beside the selected guild (a short one beside guilds with unread messages), a badge for
// mentions, and a "+" at the end to join another guild.
class GuildRail : public QListView {
    Q_OBJECT

public:
    enum Role {
        ORIGIN = Qt::UserRole + 1,
        INITIALS,
        COLOR,
        UNREAD,
        MENTIONS,
        // Not loaded, or failed: drawn faded.
        UNAVAILABLE,
        ADD_BUTTON,
    };

    static constexpr int WIDTH = 60;
    static constexpr int ICON = 40;

    explicit GuildRail(GuildStore& store, QWidget* parent = nullptr);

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

protected:
    void changeEvent(QEvent* event) override;

private:
    void update_guild(const QString& origin);
    void apply_background();
    QStandardItem* item(const QString& origin) const;

    GuildStore& store_;
    QStandardItemModel* model_ = nullptr;
    QString current_;
};

// A guild's icon: its initials on its color, in a rounded rectangle. `font` gives the family; the
// size follows the icon's.
void paint_guild_icon(QPainter& painter, const QRectF& icon, const QColor& fill, const QString& initials, QFont font);

class GuildRailDelegate : public QStyledItemDelegate {
    Q_OBJECT

public:
    using QStyledItemDelegate::QStyledItemDelegate;

    void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override;
    [[nodiscard]] QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override;
};

} // namespace binguschat::ui
