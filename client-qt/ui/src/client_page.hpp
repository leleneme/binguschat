// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include "bridge.hpp"

#include <QHash>
#include <QSet>
#include <QWidget>

class QLabel;
class QListView;
class QPushButton;
class QSplitter;
class QStackedWidget;
class QStandardItemModel;
class QTimer;
class QToolButton;

namespace binguschat::ui {

class AvatarStore;
class NotificationCenter;
class AvatarWidget;
class Composer;
class GuildRail;
class GuildStore;
class MessageView;

// The signed-in client: the guild rail, the selected guild's channels with the account at the
// bottom, the message area, and the member list.
class ClientPage : public QWidget {
    Q_OBJECT

public:
    ClientPage(Bridge& bridge, GuildStore& store, QWidget* parent = nullptr);

    void set_account(const AccountInfo& account);

    [[nodiscard]] bool member_list_shown() const;
    void set_member_list_shown(bool shown);

    // Selects a guild, or the first one when `origin` is not known.
    void select_guild(const QString& origin);

    [[nodiscard]] QString current_origin() const;
    [[nodiscard]] QString current_channel() const;

    [[nodiscard]] GuildRail* rail() const noexcept;
    [[nodiscard]] QListView* channels() const noexcept;
    [[nodiscard]] QListView* members() const noexcept;
    [[nodiscard]] MessageView* messages() const noexcept;
    [[nodiscard]] AvatarStore* avatars() const noexcept;

    // Selects a guild and one of its channels (from a notification).
    void show_channel(const QString& origin, const QString& channel_id);

    // For the Notifications entries of the guild and channel menus.
    void set_notifications(NotificationCenter* notifications);
    [[nodiscard]] Composer* composer() const noexcept;

    // What the message area says instead of messages: nothing selected, loading, a failure.
    [[nodiscard]] QString notice_text() const;

    // The line above the messages: saved messages shown while loading, or why loading failed.
    [[nodiscard]] QString message_status() const;

signals:
    void join_requested();

    // The gear beside the account: open the settings.
    void settings_requested();

    // The user showed or hid the member list here (the header's button, or dragging it closed).
    void member_list_toggled(bool shown);

    // The window title should follow: "#channel — Guild", or empty.
    void title_changed(const QString& title);

    // The user is now looking at this channel.
    void channel_shown(const QString& origin, const QString& channel_id);

    // A short notice for the status bar.
    void status_message(const QString& message);

private:
    void show_guild(const QString& origin);
    void guild_changed(const QString& origin);
    void fill_channels();
    void fill_members();
    void select_channel(const QString& channel_id);
    void update_notice();

    void open_channel();
    void close_channel();
    void request_older();
    void messages_changed(const ChannelMessagesPtr& messages);
    void messages_failed(quint64 request, const QString& origin, const QString& channel_id, const QString& message);
    void show_message_menu(QPoint position);
    void show_guild_menu(QPoint position);
    void show_channel_menu(QPoint position);
    void open_attachment(const QString& attachment_id, const QString& filename);
    void set_message_status(const QString& text);

    // The composer's text is the draft of one channel: saved after a pause, and swapped with the
    // channel's own when the selection changes.
    void save_draft();
    void switch_draft();
    void draft_restored(const QString& origin, const QString& channel_id, const QString& content);

    void send(const QString& content, const QStringList& files);
    void edit(const QString& message_id, const QString& content, int revision);
    void start_edit(const QString& message_id);
    void edit_last();

    Bridge& bridge_;
    GuildStore& store_;

    QString origin_;
    QString channel_id_;

    GuildRail* rail_ = nullptr;
    QSplitter* splitter_ = nullptr;
    QSplitter* content_splitter_ = nullptr;
    QToolButton* members_button_ = nullptr;

    QLabel* guild_name_ = nullptr;
    QLabel* guild_status_ = nullptr;
    QListView* channels_ = nullptr;
    QStandardItemModel* channel_model_ = nullptr;
    AvatarWidget* account_avatar_ = nullptr;
    QLabel* account_name_ = nullptr;
    QLabel* account_handle_ = nullptr;

    QLabel* channel_title_ = nullptr;
    QLabel* channel_topic_ = nullptr;
    QLabel* message_status_ = nullptr;
    QStackedWidget* message_stack_ = nullptr;
    QWidget* notice_page_ = nullptr;
    QLabel* notice_ = nullptr;
    QPushButton* notice_button_ = nullptr;
    MessageView* message_view_ = nullptr;
    Composer* composer_ = nullptr;

    // Drafts by origin and channel, as saved; files attached but not sent, in memory only.
    QHash<QString, QString> drafts_;
    QHash<QString, QStringList> draft_files_;
    QString draft_origin_;
    QString draft_channel_;
    QTimer* draft_timer_ = nullptr;

    // The channel open in the core, which may lag the selection by a moment.
    QString open_origin_;
    QString open_channel_;
    quint64 older_request_ = 0;
    QString older_first_;

    // Opening failed before any message was shown.
    QString open_failure_;

    // Downloads to open once ready, by request; sends, edits and deletes, to report failures.
    QHash<quint64, QString> downloads_;
    QSet<quint64> sends_;
    QSet<quint64> edits_;
    QSet<quint64> deletes_;

    QWidget* member_column_ = nullptr;
    QListView* members_ = nullptr;
    QStandardItemModel* member_model_ = nullptr;

    // Everyone's avatars; the user's own member in this guild, whose row shows the account's picture.
    AvatarStore* avatars_ = nullptr;
    NotificationCenter* notifications_ = nullptr;
    QString self_member_id_;
    QString self_avatar_file_;
    QLabel* members_partial_ = nullptr;

    // Repeats ViewGuild while a guild stays selected, so its live socket stays open.
    QTimer* view_timer_ = nullptr;
};

} // namespace binguschat::ui
