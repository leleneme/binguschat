// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include "bridge.hpp"

#include "channel_tab.hpp"

#include "quick.hpp"
#include "video_player.hpp"

#include <QHash>
#include <QPointer>
#include <QSet>
#include <QtQmlIntegration>

class QTimer;
class QWindow;

namespace binguschat::ui {

class AccountPanel;
class AvatarStore;
class LinkedImages;
class Composer;
class GuildRailModel;
class GuildStore;
class GuildTitle;
struct GuildEntry;
class MessageView;
class NotificationCenter;
class EmojiPicker;
class ProfileView;
class ProfileWindow;
class PinsPanel;
class SearchPanel;
class SideList;
class TabStrip;
class SideRows;
class PresenceStore;
class VoiceStore;

// The signed-in client: the guild rail, the selected guild's channels with the account at the
// bottom, the message area, and the member list. Drawn by ClientView.qml.
class ClientPage : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Made by MainWindow")
    Q_MOC_INCLUDE("guild_rail.hpp")
    Q_MOC_INCLUDE("search_panel.hpp")
    Q_MOC_INCLUDE("pins_panel.hpp")
    Q_MOC_INCLUDE("emoji_panel.hpp")
    Q_MOC_INCLUDE("profile_view.hpp")
    Q_MOC_INCLUDE("side_panels.hpp")
    Q_MOC_INCLUDE("sidebar_lists.hpp")
    Q_MOC_INCLUDE("tab_strip.hpp")

    Q_PROPERTY(binguschat::ui::GuildRailModel* guilds READ rail CONSTANT)
    Q_PROPERTY(binguschat::ui::GuildTitle* title READ guild_title CONSTANT)
    Q_PROPERTY(binguschat::ui::SideList* channels READ channels CONSTANT)
    Q_PROPERTY(binguschat::ui::SideList* members READ members CONSTANT)
    Q_PROPERTY(binguschat::ui::AccountPanel* account READ account_panel CONSTANT)
    Q_PROPERTY(binguschat::ui::TabStrip* strip READ tabs CONSTANT)
    Q_PROPERTY(binguschat::ui::SearchPanel* search READ search CONSTANT)
    Q_PROPERTY(binguschat::ui::PinsPanel* pins READ pins CONSTANT)
    Q_PROPERTY(binguschat::ui::EmojiPicker* emoji READ emoji CONSTANT)
    Q_PROPERTY(binguschat::ui::VideoPlayer* video READ video CONSTANT)

    // A member's profile in a card beside `card_anchor` in the scene, to its left when `card_left`;
    // null while none is open.
    Q_PROPERTY(binguschat::ui::ProfileView* card READ card NOTIFY card_changed)
    Q_PROPERTY(QPointF card_anchor READ card_anchor NOTIFY card_changed)
    Q_PROPERTY(bool card_left READ card_left NOTIFY card_changed)
    Q_PROPERTY(binguschat::ui::ChannelTab* current READ current_tab NOTIFY current_changed)
    Q_PROPERTY(bool member_list_shown READ member_list_shown NOTIFY member_list_toggled)

public:
    // `host` is the window the page is shown in, for the windows and menus it opens.
    ClientPage(Bridge& bridge, GuildStore& store, VoiceStore& voice, PresenceStore& presence, QWindow& host, ToScreen to_screen,
        QObject* parent = nullptr);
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

    [[nodiscard]] GuildRailModel* rail() const noexcept;
    [[nodiscard]] GuildTitle* guild_title() const noexcept { return guild_title_; }
    [[nodiscard]] SideList* channels() const noexcept;
    [[nodiscard]] SideList* members() const noexcept;
    [[nodiscard]] AccountPanel* account_panel() const noexcept { return account_panel_; }
    [[nodiscard]] SearchPanel* search() const noexcept { return search_panel_; }
    [[nodiscard]] MessageView* messages() const noexcept;
    [[nodiscard]] AvatarStore* avatars() const noexcept;

    void show_channel(const QString& origin, const QString& channel_id);

    [[nodiscard]] TabStrip* tabs() const noexcept;
    [[nodiscard]] PinsPanel* pins() const noexcept { return pins_panel_; }
    [[nodiscard]] EmojiPicker* emoji() const noexcept { return emoji_; }
    [[nodiscard]] VideoPlayer* video() const noexcept { return video_; }
    [[nodiscard]] ProfileView* card() const;
    [[nodiscard]] QPointF card_anchor() const noexcept { return card_anchor_; }
    [[nodiscard]] bool card_left() const noexcept { return card_left_; }
    Q_INVOKABLE void close_card();
    [[nodiscard]] ChannelTab* current_tab() const;
    Q_INVOKABLE void new_tab();
    void open_in_new_tab(const QString& origin, const QString& channel_id);
    Q_INVOKABLE void close_current_tab();

    // Ctrl+Tab and the like.
    Q_INVOKABLE void step_tab(int by);

    // Ctrl+1 to Ctrl+8, and Ctrl+9 for the last.
    Q_INVOKABLE void select_tab_number(int number);

    Q_INVOKABLE void go_back();
    Q_INVOKABLE void go_forward();

    [[nodiscard]] QString saved_tabs() const;
    void restore_tabs(const QString& saved);

    void set_notifications(NotificationCenter* notifications);
    [[nodiscard]] Composer* composer() const noexcept;

    // Into the current tab's composer, now or once it has a channel.
    void focus_composer();

    // What the message area says instead of messages: nothing selected, loading, a failure.
    [[nodiscard]] QString notice_text() const;

    // The line above the messages: saved messages shown while loading, or why loading failed.
    [[nodiscard]] QString message_status() const;

signals:
    void card_changed();
    void join_requested();

    void settings_requested();

    void guild_settings_requested(const QString& origin);

    void leave_requested(const QString& origin);

    void member_list_toggled(bool shown);

    void current_changed();

    // The window title should follow: "#channel — Guild", or empty.
    void title_changed(const QString& title);

    void channel_shown(const QString& origin, const QString& channel_id);

    // Opened, closed, moved, switched, or shows another channel.
    void tabs_changed();

    void status_message(const QString& message);

private:
    void show_guild(const QString& origin);
    void run_search();
    void close_search();

    void open_pins();
    void update_pins_button();

    // Shows a message found elsewhere (search, pins) in the current tab, selecting its channel.
    void reveal_message(const QString& origin, const QString& channel_id, const QString& message_id, const QString& cursor);
    // Selects the guild in the rail, without choosing it.
    void show_selected_guild(const QString& origin);
    void guild_changed(const QString& origin);
    void unread_changed(const QString& origin);
    void show_connection(const GuildEntry* guild);
    void fill_channels();
    void fill_voice_channels(const core::GuildState& state);
    void update_channel_badges();
    void fill_members();
    void show_presence();
    // The menu's bottom left at `corner`.
    void choose_presence(QPoint corner);
    void select_channel(const QString& channel_id);
    void popup_guild_menu(const QString& origin, QPoint global_position);
    void show_channel_menu(int row, QPoint global_position);
    void show_member_menu(int row, QPoint global_position);
    void show_voice_member_menu(const QModelIndex& index, QPoint global_position);

    void update_call();
    void update_speaking();

    // The member's profile card beside `anchor` (global), to its left when `left`; nothing if the
    // guild's state does not have them.
    void show_profile(const QString& origin, const QString& member_id, QPoint anchor, bool left);

    // The member's profile window; one per member, raised if it is open. Nothing if the guild's
    // state does not have them.
    void open_profile(const QString& origin, const QString& member_id);

    ChannelTab* add_tab(const QString& origin, const QString& channel_id);

    void align_composer(Composer& composer);
    [[nodiscard]] ChannelTab* tab_at(int index) const;
    void close_tab(int index);
    void remove_tab(int index);
    void select_tab(int index);
    void set_current(ChannelTab* tab);
    void tab_selected(int index);
    void update_tab(ChannelTab* tab);
    void refresh_tab(int index);

    void update_history();

    // Into the composer when asked for, or when the focus is nowhere the user can see (another tab).
    void take_focus();

    void follow_tab();

    Bridge& bridge_;
    GuildStore& store_;
    VoiceStore& voice_;
    PresenceStore& presence_;
    OpenChannels open_channels_;
    DraftStore* drafts_ = nullptr;

    QString origin_;
    QString channel_id_;

    // A guild picked from the rail opens its first channel once the channels are known.
    bool pick_first_channel_ = false;

    bool composer_focus_wanted_ = false;

    QWindow& host_;
    ToScreen to_screen_;

    GuildRailModel* rail_ = nullptr;
    TabStrip* tabs_ = nullptr;
    ChannelTab* current_ = nullptr;

    GuildTitle* guild_title_ = nullptr;
    SideList* channels_ = nullptr;
    SideRows* channel_model_ = nullptr;
    QString account_id_;
    QString account_name_;
    QString account_username_;
    AccountPanel* account_panel_ = nullptr;

    // Guild actions a moderator asked for from the channel list.
    QSet<quint64> moderation_requests_;

    SearchPanel* search_panel_ = nullptr;
    PinsPanel* pins_panel_ = nullptr;
    EmojiPicker* emoji_ = nullptr;
    QPointer<ProfileView> card_;
    QString card_member_;

    // The card last closed: whose, and the press it closed on.
    QString closed_card_member_;
    quint64 card_closed_on_press_ = 0;
    QPointF card_anchor_;
    bool card_left_ = false;
    bool member_list_ = true;

    SideList* members_ = nullptr;
    SideRows* member_model_ = nullptr;

    // Presence changes arrive one member at a time; the list is rebuilt once for a burst of them.
    QTimer* presence_refill_ = nullptr;

    AvatarStore* avatars_ = nullptr;
    LinkedImages* links_ = nullptr;
    VideoPlayer* video_ = nullptr;
    NotificationCenter* notifications_ = nullptr;
    QString self_member_id_;

    // The guild the member list shows, so a refill for the same guild keeps its scroll position.
    QString members_origin_;
    QString self_avatar_file_;

    // Open profile windows, by guild origin and member ID.
    QHash<QString, QPointer<ProfileWindow>> profile_windows_;

    // Counts clicks on the member list, so a double click can cancel the card its first click began.
    quint64 member_click_ = 0;

    // Repeats ViewGuild while a guild stays selected, so its live socket stays open.
    QTimer* view_timer_ = nullptr;
};

} // namespace binguschat::ui
