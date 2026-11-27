// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include <QString>
#include <QStyledItemDelegate>

#include <functional>

class QAbstractItemView;

namespace binguschat::ui {

class AvatarStore;

inline constexpr int CHANNEL_ID = Qt::UserRole + 1;

// Member rows: who they are, for the avatar.
inline constexpr int MEMBER_ID = Qt::UserRole + 2;
inline constexpr int MEMBER_ISSUER = Qt::UserRole + 3;
inline constexpr int MEMBER_AVATAR = Qt::UserRole + 4;
inline constexpr int MEMBER_AVATAR_SIDE = 24;

// Rows with some air around them, and a selection inset from the edges.
class RowDelegate : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override;
    [[nodiscard]] QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override;
};

// A channel row: a muted "#", the name (semibold while unread), and the unread count in a badge.
class ChannelDelegate : public RowDelegate {
public:
    using RowDelegate::RowDelegate;

    void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override;
};

// The member list: each member with their avatar (initials until it arrives). Pictures are asked
// for as rows are painted, so a long list fetches only what is scrolled into view.
class MemberDelegate : public RowDelegate {
public:
    // `own_picture` gives the account's picture for the user's own member (empty for anyone
    // else): it may be newer than the copy the guild has.
    MemberDelegate(AvatarStore& avatars, std::function<QString(const QString&)> own_picture, QObject* parent);

    void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override;
    [[nodiscard]] QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override;

protected:
    void initStyleOption(QStyleOptionViewItem* option, const QModelIndex& index) const override;

private:
    AvatarStore& avatars_;
    std::function<QString(const QString&)> own_picture_;
};

// Side columns share the window's tone; their lists draw no background of their own. Roles,
// not colors, so a theme change carries over.
void sidebar_list(QAbstractItemView* view);

} // namespace binguschat::ui
