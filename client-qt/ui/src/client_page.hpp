// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include "bridge.hpp"

#include "channel_tab.hpp"

#include <QHash>
#include <QPointer>
#include <QSet>
#include <QWidget>

class QAction;
class QLabel;
class QLineEdit;
class QListView;
class QSplitter;
class QStackedWidget;
class QStandardItemModel;
class QTabBar;
class QTimer;
class QToolButton;

namespace binguschat::ui {

class AvatarStore;
class AvatarWidget;
class Composer;
class GuildRail;
class GuildStore;
class IconButton;
struct GuildEntry;
class MessageView;
class NotificationCenter;
class PinsPanel;
class SearchPanel;
class PresenceStore;
class VoiceStore;

// The signed-in client: the guild rail, the selected guild's channels with the account at the
// bottom, the message area, and the member list.
class ClientPage : public QWidget {
    Q_OBJECT

public:
    // A channel row's new messages since the user last looked.
    static constexpr int CHANNEL_UNREAD = Qt::UserRole + 5;

    ClientPage(Bridge& bridge, GuildStore& store, VoiceStore& voice, PresenceStore& presence, QWidget* parent = nullptr);
    ~ClientPage() override;

    ClientPage(const ClientPage&) = delete;
    ClientPage& operator=(const ClientPage&) = delete;
    ClientPage(ClientPage&&) = delete;
    ClientPage& operator=(ClientPage&&) = delete;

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

    // In the current tab.
    void show_channel(const QString& origin, const QString& channel_id);

    [[nodiscard]] QTabBar* tabs() const noexcept;
    [[nodiscard]] ChannelTab* current_tab() const;
    void new_tab();
    void open_in_new_tab(const QString& origin, const QString& channel_id);
    void close_current_tab();

    // The open tabs as a setting, and back.
    [[nodiscard]] QString saved_tabs() const;
    void restore_tabs(const QString& saved);

    // For the Notifications entries of the guild and channel menus.
    void set_notifications(NotificationCenter* notifications);
    [[nodiscard]] Composer* composer() const noexcept;

    // Into the current tab's composer, now or once it has a channel.
    void focus_composer();

    // What the message area says instead of messages: nothing selected, loading, a failure.
    [[nodiscard]] QString notice_text() const;

    // The line above the messages: saved messages shown while loading, or why loading failed.
    [[nodiscard]] QString message_status() const;

signals:
    void join_requested();

    // The gear beside the account: open the settings.
    void settings_requested();

    // Open the settings of a guild.
    void guild_settings_requested(const QString& origin);

    // Leave a guild, after the user confirms.
    void leave_requested(const QString& origin);

    // The user showed or hid the member list here (the header's button, or dragging it closed).
    void member_list_toggled(bool shown);

    // The window title should follow: "#channel — Guild", or empty.
    void title_changed(const QString& title);

    // The user is now looking at this channel.
    void channel_shown(const QString& origin, const QString& channel_id);

    // Opened, closed, moved, switched, or shows another channel.
    void tabs_changed();

    // A short notice for the status bar.
    void status_message(const QString& message);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;
    void changeEvent(QEvent* event) override;

private:
    void show_guild(const QString& origin);
    void run_search();
    void close_search();

    // The current channel's pins, in a popup under the pin button.
    void open_pins();
    void update_pins_button();

    // Shows a message found elsewhere (search, pins) in the current tab, selecting its channel.
    void reveal_message(const QString& origin, const QString& channel_id, const QString& message_id, const QString& cursor);
    void update_search_icon();
    void update_side();
    void guild_changed(const QString& origin);
    void unread_changed(const QString& origin);
    void show_connection(const GuildEntry* guild);
    void fill_channels();
    void fill_voice_channels(const core::GuildState& state);
    void update_channel_badges();
    void fill_members();
    void show_presence();
    void choose_presence();
    void select_channel(const QString& channel_id);
    void show_guild_menu(QPoint position);
    void popup_guild_menu(const QString& origin, QPoint global_position);
    void show_channel_menu(QPoint position);
    void show_member_menu(QPoint position);
    void show_voice_member_menu(const QModelIndex& index, QPoint global_position);

    // The call bar and the account's mute and deafen buttons follow the call.
    void update_call();
    void update_speaking();

    // The member's profile card beside `anchor` (global), to its left when `left`; nothing if the
    // guild's state does not have them.
    void show_profile(const QString& origin, const QString& member_id, QPoint anchor, bool left);

    // The member's profile window; one per member, raised if it is open. Nothing if the guild's
    // state does not have them.
    void open_profile(const QString& origin, const QString& member_id);

    ChannelTab* add_tab(const QString& origin, const QString& channel_id);

    // The composer's field starts level with the account bar beside it.
    void align_composer(Composer& composer);
    [[nodiscard]] ChannelTab* tab_at(int index) const;
    void close_tab(int index);
    void remove_tab(int index);
    void select_tab(int index);
    void tab_selected(int index);
    void update_tab(ChannelTab* tab);
    void update_tab_icon(int index);

    // In the current tab's history.
    void go_back();
    void go_forward();
    void update_history();

    // Into the composer when asked for, or when the focus is nowhere the user can see (another tab).
    void take_focus();

    // The rail and the lists follow the current tab.
    void follow_tab();

    Bridge& bridge_;
    GuildStore& store_;
    VoiceStore& voice_;
    PresenceStore& presence_;
    OpenChannels open_channels_;
    DraftStore* drafts_ = nullptr;

    // The current tab's guild and channel.
    QString origin_;
    QString channel_id_;

    // A guild picked from the rail opens its first channel once the channels are known.
    bool pick_first_channel_ = false;

    bool composer_focus_wanted_ = false;

    GuildRail* rail_ = nullptr;
    QSplitter* splitter_ = nullptr;
    QSplitter* content_splitter_ = nullptr;
    QTabBar* tab_bar_ = nullptr;
    QStackedWidget* tab_stack_ = nullptr;
    QToolButton* members_button_ = nullptr;
    QToolButton* back_button_ = nullptr;
    QToolButton* forward_button_ = nullptr;
    QToolButton* pins_button_ = nullptr;
    QLineEdit* search_ = nullptr;
    QAction* search_icon_ = nullptr;

    QLabel* guild_name_ = nullptr;
    QLabel* guild_dot_ = nullptr;
    QLabel* channels_heading_ = nullptr;
    QListView* channels_ = nullptr;
    QStandardItemModel* channel_model_ = nullptr;
    QString account_id_;
    AvatarWidget* account_avatar_ = nullptr;
    QWidget* account_bar_ = nullptr;
    QLabel* account_name_ = nullptr;
    QLabel* account_handle_ = nullptr;
    IconButton* mute_button_ = nullptr;
    IconButton* deafen_button_ = nullptr;

    QWidget* call_bar_ = nullptr;
    QLabel* call_state_ = nullptr;
    QLabel* call_where_ = nullptr;

    // Guild actions a moderator asked for from the channel list.
    QSet<quint64> moderation_requests_;

    SearchPanel* search_panel_ = nullptr;
    PinsPanel* pins_panel_ = nullptr;
    bool member_list_ = true;

    QWidget* member_column_ = nullptr;
    QListView* members_ = nullptr;
    QStandardItemModel* member_model_ = nullptr;

    // Presence changes arrive one member at a time; the list is rebuilt once for a burst of them.
    QTimer* presence_refill_ = nullptr;
    QLabel* members_partial_ = nullptr;

    AvatarStore* avatars_ = nullptr;
    NotificationCenter* notifications_ = nullptr;
    QString self_member_id_;

    // The guild the member list shows, so a refill for the same guild keeps its scroll position.
    QString members_origin_;
    QString self_avatar_file_;

    // Open profile windows, by guild origin and member ID.
    QHash<QString, QPointer<QWidget>> profile_windows_;

    // Counts clicks on the member list, so a double click can cancel the card its first click began.
    quint64 member_click_ = 0;

    // Repeats ViewGuild while a guild stays selected, so its live socket stays open.
    QTimer* view_timer_ = nullptr;
};

} // namespace binguschat::ui
