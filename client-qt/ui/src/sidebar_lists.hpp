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

// A core::PresenceStatus, on member rows of guilds that report presence.
inline constexpr int MEMBER_PRESENCE = Qt::UserRole + 8;
inline constexpr int MEMBER_AVATAR_SIDE = 24;
inline constexpr int VOICE_AVATAR_SIDE = 20;

// Rows with some air around them, and a selection inset from the edges.
class RowDelegate : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override;
    [[nodiscard]] QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override;
};

// What a row of the channel list is. Rows without a kind are text channels.
inline constexpr int CHANNEL_KIND = Qt::UserRole + 6;

enum ChannelKind {
    TEXT_CHANNEL,
    SECTION_HEADING,
    VOICE_CHANNEL,

    // A member in the voice channel above; CHANNEL_ID is that channel, and MEMBER_* the member.
    VOICE_MEMBER,
};

// On voice rows: for a member, how they appear; for a channel, whether it is the user's call.
inline constexpr int VOICE_FLAGS = Qt::UserRole + 7;

enum VoiceFlag {
    VOICE_SELF_MUTE = 1,
    VOICE_SELF_DEAF = 2,
    VOICE_SERVER_MUTE = 4,
    VOICE_CAMERA = 8,
    VOICE_SCREEN = 16,
    VOICE_SPEAKING = 32,
    VOICE_IN_CALL = 64,
};

// The channel list: text channels with a muted "#", the name (semibold while unread) and the unread
// count in a badge; section headings; voice channels with a speaker; and the members in them, with
// an outline while they speak and icons for how they are muted.
class ChannelDelegate : public RowDelegate {
public:
    // `own_picture` as for MemberDelegate.
    ChannelDelegate(AvatarStore& avatars, std::function<QString(const QString&)> own_picture, QObject* parent);

    void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override;
    [[nodiscard]] QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override;

private:
    void paint_text(QPainter* painter, const QStyleOptionViewItem& item, const QModelIndex& index, const QString& name) const;
    void paint_heading(QPainter* painter, const QStyleOptionViewItem& item, const QString& name) const;
    void paint_voice_member(QPainter* painter, const QStyleOptionViewItem& item, const QModelIndex& index, const QString& name) const;

    AvatarStore& avatars_;
    std::function<QString(const QString&)> own_picture_;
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
