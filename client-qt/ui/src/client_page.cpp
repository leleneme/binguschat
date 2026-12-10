// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "client_page.hpp"
#include "style.hpp"

#include "bridge.hpp"
#include "avatar.hpp"
#include "composer.hpp"
#include "guild_settings_common.hpp"
#include "guild_rail.hpp"
#include "guild_store.hpp"
#include "icons.hpp"
#include "message_model.hpp"
#include "message_view.hpp"
#include "notifications.hpp"
#include "presence_store.hpp"
#include "profile_view.hpp"
#include "quick.hpp"
#include "screen_share_dialog.hpp"
#include "pins_panel.hpp"
#include "search_panel.hpp"
#include "search_query.hpp"
#include "settings_common.hpp"
#include "side_panels.hpp"
#include "sidebar_lists.hpp"
#include "tab_strip.hpp"
#include "voice_store.hpp"

#include <QActionGroup>
#include <QApplication>
#include <QClipboard>
#include <QEvent>
#include <QFrame>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QShortcut>
#include <QSplitter>
#include <QStackedWidget>
#include <QStyle>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <functional>
#include <map>
#include <ranges>
#include <utility>

namespace binguschat::ui {

namespace {

    using namespace std::chrono_literals;

    // ViewGuild must come again within 10 minutes to keep the guild active; refresh well before.
    constexpr auto VIEW_INTERVAL = 4min;

    constexpr int SEARCH_WIDTH = 340;

    QFrame* separator(QWidget* parent)
    {
        auto* line = new QFrame { parent };
        line->setFrameShape(QFrame::HLine);
        line->setFrameShadow(QFrame::Sunken);
        return line;
    }

} // namespace

ClientPage::ClientPage(Bridge& bridge, GuildStore& store, VoiceStore& voice, PresenceStore& presence, QWidget* parent)
    : QWidget { parent }
    , bridge_ { bridge }
    , store_ { store }
    , voice_ { voice }
    , presence_ { presence }
{
    drafts_ = new DraftStore { bridge_, this };
    avatars_ = new AvatarStore { bridge_, this };

    rail_ = new GuildRail { store_, this };
    rail_->setObjectName("rail");

    splitter_ = new QSplitter { Qt::Horizontal, this };
    splitter_->setChildrenCollapsible(false);
    splitter_->setHandleWidth(1);

    auto* channel_column = new QWidget { splitter_ };
    channel_column->setMinimumWidth(160);
    channel_column->setObjectName("channel_column");
    channel_column->setAttribute(Qt::WA_StyledBackground);

    guild_title_ = new GuildTitle { this };
    auto* guild_title = new QuickPanel { QStringLiteral("GuildTitleBar"), { { QStringLiteral("title"), QVariant::fromValue(guild_title_) } }, channel_column };

    connect(guild_title_, &GuildTitle::menu_requested, this,
        [this, guild_title](QPointF position) { popup_guild_menu(origin_, guild_title->global(position)); });

    auto own_picture = [this](const QString& member_id) { return member_id == self_member_id_ ? self_avatar_file_ : QString { }; };

    channel_model_ = new SideRows { *avatars_, own_picture, this };
    channels_ = new SideListView { *channel_model_, QStringLiteral("ChannelList"), channel_column };
    channels_->setObjectName("channels");

    account_panel_ = new AccountPanel { this };
    account_box_ = new QuickPanel { QStringLiteral("AccountBar"), { { QStringLiteral("panel"), QVariant::fromValue(account_panel_) } }, channel_column };

    connect(account_panel_, &AccountPanel::settings_requested, this, &ClientPage::settings_requested);
    connect(account_panel_, &AccountPanel::mute_toggled, &voice_, &VoiceStore::toggle_muted);
    connect(account_panel_, &AccountPanel::deafen_toggled, &voice_, &VoiceStore::toggle_deafened);
    connect(account_panel_, &AccountPanel::leave_requested, &voice_, &VoiceStore::leave);
    connect(account_panel_, &AccountPanel::camera_toggled, &voice_, &VoiceStore::toggle_camera);
    connect(account_panel_, &AccountPanel::screen_toggled, this, [this] { ScreenShareDialog::toggle(voice_, window()); });
    connect(account_panel_, &AccountPanel::presence_requested, this, [this](QPointF position) { choose_presence(account_box_->global(position)); });
    connect(&voice_, &VoiceStore::camera_changed, this, &ClientPage::update_call);
    connect(&voice_, &VoiceStore::screen_changed, this, &ClientPage::update_call);

    connect(account_panel_, &AccountPanel::account_height_changed, this, [this] {
        for (int index = 0; index < tabs_->count(); ++index) {
            align_composer(*tab_at(index)->composer());
        }
    });

    // Guild operators need the account ID, not the username, to make someone an owner.
    connect(account_panel_, &AccountPanel::menu_requested, this, [this](QPointF position) {
        if (account_id_.isEmpty()) {
            return;
        }

        QMenu menu { this };
        menu.addAction(tr("Copy User &ID"), this, [this] { QApplication::clipboard()->setText(account_id_); });
        menu.exec(account_box_->global(position));
    });

    auto* channel_layout = new QVBoxLayout { channel_column };
    channel_layout->setContentsMargins(0, 0, 0, 0);
    channel_layout->setSpacing(0);

    channel_layout->addWidget(guild_title);
    channel_layout->addWidget(separator(channel_column));
    channel_layout->addWidget(channels_, 1);
    channel_layout->addWidget(account_box_);

    auto* content_column = new QWidget { splitter_ };

    // The header: history, the tabs and a new one, then the channel's tools.
    tab_header_ = new TabHeader { content_column };
    tabs_ = tab_header_->strip();

    content_splitter_ = new QSplitter { Qt::Horizontal, content_column };
    content_splitter_->setHandleWidth(1);

    tab_stack_ = new QStackedWidget { content_splitter_ };
    tab_stack_->setMinimumWidth(240);

    member_column_ = new QWidget { content_splitter_ };
    member_column_->setMinimumWidth(150);
    member_column_->setObjectName("member_column");
    member_column_->setAttribute(Qt::WA_StyledBackground);

    member_model_ = new SideRows { *avatars_, own_picture, this };
    members_ = new SideListView { *member_model_, QStringLiteral("MemberList"), member_column_ };
    members_->setObjectName("members");

    connect(members_, &SideListView::menu_requested, this, &ClientPage::show_member_menu);

    // A click waits out the double-click interval, so a double click opens the window instead.
    connect(members_, &SideListView::double_clicked, this, [this](int row) {
        ++member_click_;

        if (QString member_id = member_model_->index(row, 0).data(MEMBER_ID).toString(); !member_id.isEmpty()) {
            open_profile(origin_, member_id);
        }
    });

    connect(members_, &SideListView::clicked, this, [this](int row, QPoint anchor) {
        QString member_id = member_model_->index(row, 0).data(MEMBER_ID).toString();

        if (member_id.isEmpty()) {
            return;
        }

        quint64 click = ++member_click_;

        QTimer::singleShot(QApplication::doubleClickInterval(), this, [this, click, member_id, anchor] {
            if (click == member_click_) {
                show_profile(origin_, member_id, anchor, true);
            }
        });
    });

    auto* member_layout = new QVBoxLayout { member_column_ };
    member_layout->setContentsMargins(0, 0, 0, 0);
    member_layout->setSpacing(0);
    member_layout->addWidget(members_, 1);

    search_panel_ = new SearchPanel { bridge_, store_, *avatars_, content_splitter_ };
    search_panel_->hide();

    content_splitter_->addWidget(tab_stack_);
    content_splitter_->addWidget(member_column_);
    content_splitter_->addWidget(search_panel_);
    content_splitter_->setStretchFactor(0, 1);
    content_splitter_->setStretchFactor(1, 0);
    content_splitter_->setStretchFactor(2, 0);
    content_splitter_->setCollapsible(0, false);
    content_splitter_->setSizes({ 600, 200 });

    auto* content_layout = new QVBoxLayout { content_column };
    content_layout->setContentsMargins(0, 0, 0, 0);
    content_layout->setSpacing(0);
    content_layout->addWidget(tab_header_);
    content_layout->addWidget(separator(content_column));
    content_layout->addWidget(content_splitter_, 1);

    splitter_->addWidget(channel_column);
    splitter_->addWidget(content_column);
    splitter_->setStretchFactor(0, 0);
    splitter_->setStretchFactor(1, 1);
    splitter_->setSizes({ 220, 800 });

    connect(tabs_, &TabStrip::members_toggled, this, [this] {
        set_member_list_shown(!member_list_);
        emit member_list_toggled(member_list_);
    });

    connect(content_splitter_, &QSplitter::splitterMoved, this, [this] {
        if (search_panel_->isHidden() && content_splitter_->sizes().value(1) == 0 && member_list_shown()) {
            set_member_list_shown(false);
            emit member_list_toggled(false);
        }
    });

    auto* rail_line = new QFrame { this };
    rail_line->setFrameShape(QFrame::VLine);
    rail_line->setFrameShadow(QFrame::Sunken);

    auto* layout = new QHBoxLayout { this };
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(rail_);
    layout->addWidget(rail_line);
    layout->addWidget(splitter_, 1);

    view_timer_ = new QTimer { this };
    view_timer_->setInterval(VIEW_INTERVAL);

    // The guild of a call stays active too, or its voice states would be dropped mid-call.
    connect(view_timer_, &QTimer::timeout, this, [this] {
        if (!origin_.isEmpty()) {
            bridge_.view_guild(origin_);
        }

        if (voice_.in_call() && voice_.call_origin() != origin_) {
            bridge_.view_guild(voice_.call_origin());
        }
    });

    connect(&voice_, &VoiceStore::call_changed, this, [this] {
        update_call();
        update_speaking();
    });

    connect(&voice_, &VoiceStore::speakers_changed, this, &ClientPage::update_speaking);
    connect(&voice_, &VoiceStore::notice, this, &ClientPage::status_message);

    connect(&voice_, &VoiceStore::states_changed, this, [this](const QString& origin) {
        if (origin == origin_) {
            fill_channels();
        }
    });

    presence_refill_ = new QTimer { this };
    presence_refill_->setSingleShot(true);
    presence_refill_->setInterval(250);
    connect(presence_refill_, &QTimer::timeout, this, &ClientPage::fill_members);

    connect(&presence_, &PresenceStore::changed, this, &ClientPage::show_presence);
    connect(&presence_, &PresenceStore::presences_changed, this, [this](const QString& origin) {
        if (origin == origin_ && !presence_refill_->isActive()) {
            presence_refill_->start();
        }
    });

    show_presence();

    connect(&bridge_, &Bridge::guild_action_failed, this, [this](quint64 request, const QString&, const QString& message) {
        if (moderation_requests_.remove(request)) {
            emit status_message(message);
        }
    });

    connect(&bridge_, &Bridge::guild_action_done, this, [this](quint64 request) { moderation_requests_.remove(request); });

    connect(channels_, &SideListView::clicked, this, [this](int row) {
        QModelIndex index = channel_model_->index(row, 0);
        QString channel_id = index.data(CHANNEL_ID).toString();

        switch (index.data(CHANNEL_KIND).toInt()) {
        case TEXT_CHANNEL:
            select_channel(channel_id);
            break;
        case VOICE_CHANNEL:
            voice_.join(origin_, channel_id);
            current_tab()->show_channel(origin_, channel_id);
            follow_tab();
            emit tabs_changed();
            break;
        default:
            break;
        }
    });

    connect(channels_, &SideListView::opened_apart, this, [this](int row) {
        if (QModelIndex index = channel_model_->index(row, 0); index.data(CHANNEL_KIND).toInt() == TEXT_CHANNEL) {
            open_in_new_tab(origin_, index.data(CHANNEL_ID).toString());
        }
    });

    connect(tabs_, &TabStrip::search_requested, this, &ClientPage::run_search);
    connect(tabs_, &TabStrip::search_closed, this, &ClientPage::close_search);

    connect(search_panel_, &SearchPanel::close_requested, this, &ClientPage::close_search);

    connect(search_panel_, &SearchPanel::message_chosen, this, &ClientPage::reveal_message);

    pins_panel_ = new PinsPanel { bridge_, store_, *avatars_, this };
    pins_panel_->hide();
    connect(pins_panel_, &PinsPanel::message_chosen, this, &ClientPage::reveal_message);
    connect(tabs_, &TabStrip::pins_requested, this, &ClientPage::open_pins);

    connect(tabs_, &TabStrip::new_tab_requested, this, &ClientPage::new_tab);
    connect(tabs_, &TabStrip::back_requested, this, &ClientPage::go_back);
    connect(tabs_, &TabStrip::forward_requested, this, &ClientPage::go_forward);
    connect(tabs_, &TabStrip::selected, this, &ClientPage::tab_selected);
    connect(tabs_, &TabStrip::close_requested, this, &ClientPage::close_tab);
    connect(tabs_, &TabStrip::moved, this, &ClientPage::tabs_changed);

    auto shortcut = [this](const QKeySequence& keys, auto action) {
        auto* added = new QShortcut { keys, this };
        added->setContext(Qt::WindowShortcut);
        connect(added, &QShortcut::activated, this, action);
    };

    shortcut(QKeySequence { Qt::CTRL | Qt::Key_Tab }, [this] { tabs_->select((tabs_->current() + 1) % tabs_->count()); });
    shortcut(QKeySequence { Qt::CTRL | Qt::SHIFT | Qt::Key_Backtab },
        [this] { tabs_->select((tabs_->current() + tabs_->count() - 1) % tabs_->count()); });

    shortcut(QKeySequence { Qt::ALT | Qt::Key_Left }, &ClientPage::go_back);
    shortcut(QKeySequence { Qt::ALT | Qt::Key_Right }, &ClientPage::go_forward);

    for (int number = 1; number <= 9; ++number) {
        shortcut(QKeySequence { Qt::CTRL | static_cast<Qt::Key>(Qt::Key_0 + number) }, [this, number] {
            tabs_->select(number == 9 ? tabs_->count() - 1 : std::min(number - 1, tabs_->count() - 1));
        });
    }

    connect(rail_, &GuildRail::guild_selected, this, &ClientPage::show_guild);
    connect(rail_, &GuildRail::add_requested, this, &ClientPage::join_requested);
    connect(&store_, &GuildStore::guild_changed, this, &ClientPage::guild_changed);
    connect(&store_, &GuildStore::unread_changed, this, &ClientPage::unread_changed);

    connect(&store_, &GuildStore::connection_changed, this, [this](const QString& origin) {
        if (origin == origin_) {
            show_connection(store_.find(origin));
        }
    });

    connect(&store_, &GuildStore::guild_added, this, [this](const QString& origin) {
        if (origin_.isEmpty()) {
            rail_->select(origin);
        } else if (origin == origin_) {
            rail_->show_selected(origin);
        }
    });

    connect(&store_, &GuildStore::guild_removed, this, [this](const QString& origin) {
        // Profiles show the guild's members, which it no longer shares.
        for (auto window = profile_windows_.begin(); window != profile_windows_.end();) {
            if (window.key().startsWith(origin + QLatin1Char('\n'))) {
                if (*window) {
                    (*window)->close();
                }

                window = profile_windows_.erase(window);
            } else {
                ++window;
            }
        }

        for (int index = 0; index < tabs_->count(); ++index) {
            if (ChannelTab* tab = tab_at(index); tab->origin() == origin) {
                tab->show_channel({ }, { });
            }
        }

        if (origin == origin_) {
            follow_tab();
        }

        if (origin_.isEmpty() && !store_.origins().isEmpty()) {
            rail_->select(store_.origins().front());
        }

        emit tabs_changed();
    });

    // Signing out on purpose starts over with one empty tab.
    connect(&bridge_, &Bridge::signed_out, this, [this](const QString&, bool requested) {
        if (!requested) {
            return;
        }

        while (tabs_->count() > 1) {
            remove_tab(tabs_->count() - 1);
        }

        select_tab(0);
        current_tab()->show_channel({ }, { });
        current_tab()->clear_history();

        follow_tab();
        emit tabs_changed();
    });

    connect(rail_, &GuildRail::menu_requested, this, &ClientPage::popup_guild_menu);
    connect(channels_, &SideListView::menu_requested, this, &ClientPage::show_channel_menu);

    add_tab({ }, { });
    follow_tab();
    update_call();
}

ClientPage::~ClientPage()
{
    // Before the open channels and drafts they use, those closed but not yet deleted included.
    qDeleteAll(findChildren<ChannelTab*>());
}

void ClientPage::set_account(const AccountInfo& account)
{
    account_id_ = account.id;
    account_name_ = account.name();
    account_username_ = account.username;
    self_avatar_file_ = account.avatar_file;
    show_presence();

    for (int index = 0; index < tabs_->count(); ++index) {
        tab_at(index)->set_self_avatar(self_avatar_file_);
    }

    channel_model_->refresh_pictures();
    member_model_->refresh_pictures();
}

bool ClientPage::member_list_shown() const
{
    return member_list_;
}

void ClientPage::set_member_list_shown(bool shown)
{
    member_list_ = shown;

    tabs_->set_members_shown(shown);

    update_side();
}

void ClientPage::update_side()
{
    bool searching = !search_panel_->isHidden();
    member_column_->setVisible(member_list_ && !searching);

    int total = content_splitter_->width();
    QList<int> sizes = content_splitter_->sizes();

    if (searching && sizes.value(2) == 0) {
        content_splitter_->setSizes({ std::max(240, total - SEARCH_WIDTH), 0, SEARCH_WIDTH });
    } else if (!searching && member_list_ && sizes.value(1) == 0) {
        content_splitter_->setSizes({ std::max(240, total - 200), 200, 0 });
    }
}

void ClientPage::run_search()
{
    const GuildEntry* guild = store_.find(origin_);

    if (guild == nullptr) {
        return;
    }

    SearchQuery query = parse_search(tabs_->search_text(), guild->state.get());

    if (query.error.isEmpty() && query.empty()) {
        return;
    }

    search_panel_->show();
    update_side();

    if (query.error.isEmpty()) {
        search_panel_->search(origin_, query);
    } else {
        search_panel_->show_message(query.error);
    }
}

void ClientPage::close_search()
{
    tabs_->set_search_text({ });
    search_panel_->clear();
    search_panel_->hide();
    update_side();
}

void ClientPage::select_guild(const QString& origin)
{
    if (store_.find(origin) != nullptr) {
        rail_->select(origin);
    } else if (!store_.origins().isEmpty()) {
        rail_->select(store_.origins().front());
    }
}

QString ClientPage::current_origin() const
{
    return origin_;
}

QString ClientPage::current_channel() const
{
    return channel_id_;
}

GuildRail* ClientPage::rail() const noexcept
{
    return rail_;
}

SideListView* ClientPage::channels() const noexcept
{
    return channels_;
}

SideListView* ClientPage::members() const noexcept
{
    return members_;
}

MessageView* ClientPage::messages() const noexcept
{
    return current_tab()->messages();
}

Composer* ClientPage::composer() const noexcept
{
    return current_tab()->composer();
}

AvatarStore* ClientPage::avatars() const noexcept
{
    return avatars_;
}

TabStrip* ClientPage::tabs() const noexcept
{
    return tabs_;
}

ChannelTab* ClientPage::current_tab() const
{
    return static_cast<ChannelTab*>(tab_stack_->currentWidget());
}

QString ClientPage::notice_text() const
{
    return current_tab()->notice_text();
}

QString ClientPage::message_status() const
{
    return current_tab()->message_status();
}

void ClientPage::set_notifications(NotificationCenter* notifications)
{
    notifications_ = notifications;
}

void ClientPage::show_channel(const QString& origin, const QString& channel_id)
{
    if (store_.find(origin) == nullptr) {
        return;
    }

    current_tab()->show_channel(origin, channel_id);
    follow_tab();
    emit tabs_changed();
}

void ClientPage::show_guild(const QString& origin)
{
    current_tab()->show_channel(origin, { });
    follow_tab();
    pick_first_channel_ = true;
    fill_channels();
    emit tabs_changed();
}

void ClientPage::guild_changed(const QString& origin)
{
    for (int index = 0; index < tabs_->count(); ++index) {
        tab_at(index)->guild_changed(origin);

        if (tab_at(index)->origin() == origin) {
            refresh_tab(index);
        }
    }

    if (origin == voice_.call_origin()) {
        update_call();
    }

    if (origin != origin_) {
        return;
    }

    const GuildEntry* guild = store_.find(origin);

    show_connection(guild);
    tabs_->set_search_hint(guild ? tr("Search %1").arg(guild->name()) : tr("Search"));

    fill_channels();
    fill_members();
    update_pins_button();
}

void ClientPage::reveal_message(const QString& origin, const QString& channel_id, const QString& message_id, const QString& cursor)
{
    if (origin != origin_) {
        return;
    }

    for (int row = 0; row < channel_model_->rowCount(); ++row) {
        if (channel_model_->item(row)->data(CHANNEL_ID).toString() == channel_id) {
            select_channel(channel_id);
            current_tab()->show_message(origin, channel_id, message_id, cursor);
            return;
        }
    }
}

void ClientPage::open_pins()
{
    if (tabs_->pins_available()) {
        pins_panel_->open(origin_, channel_id_, tab_header_->global(tabs_->pins_corner()));
    }
}

void ClientPage::update_pins_button()
{
    const core::Channel* channel = find_channel(store_.find(origin_), channel_id_);

    bool usable = channel != nullptr && channel->type != "voice" && channel->permissions.read_history;
    tabs_->set_pins_available(usable);

    if (!usable && pins_panel_->isVisible()) {
        pins_panel_->hide();
    }
}

void ClientPage::unread_changed(const QString& origin)
{
    for (int index = 0; index < tabs_->count(); ++index) {
        if (tab_at(index)->origin() == origin) {
            refresh_tab(index);
        }
    }

    if (origin == origin_) {
        update_channel_badges();
    }
}

void ClientPage::update_channel_badges()
{
    const GuildEntry* guild = store_.find(origin_);

    if (guild == nullptr) {
        return;
    }

    for (int row = 0; row < channel_model_->rowCount(); ++row) {
        QStandardItem* item = channel_model_->item(row);
        quint64 unread = guild->unread.value(item->data(CHANNEL_ID).toString());

        if (item->data(CHANNEL_UNREAD).toULongLong() != unread) {
            item->setData(unread, CHANNEL_UNREAD);
        }
    }
}

void ClientPage::show_connection(const GuildEntry* guild)
{
    if (guild == nullptr) {
        guild_title_->set({ }, { }, { });
        return;
    }

    auto [name, tip] = [&]() -> std::pair<const char*, QString> {
        switch (guild->connection) {
        case core::GuildConnection::CONNECTED:
            return { "connected", tr("Connected") };
        case core::GuildConnection::DISCONNECTED:
            return { "disconnected", tr("Disconnected; trying again") };
        case core::GuildConnection::PENDING:
            break;
        }

        return { "pending", tr("Connecting…") };
    }();

    // Why the guild is not up to date, which has no room under its name in a narrow sidebar.
    if (guild->status == GuildEntry::Status::CACHED) {
        tip += QStringLiteral("\n") + tr("Offline copy; updating…");
    } else if (!guild->failure.isEmpty()) {
        tip += QStringLiteral("\n") + guild->failure;
    }

    guild_title_->set(guild->name(), QLatin1StringView { name }, tip);
}

void ClientPage::fill_channels()
{
    const GuildEntry* guild = store_.find(origin_);

    // The list is rebuilt whenever someone joins or leaves a call; the reader keeps their place.
    channel_model_->clear();
    channels_->list().set_current(channel_id_);

    bool any_text = guild != nullptr && guild->state
        && std::ranges::any_of(guild->state->channels, [](const core::Channel& channel) { return channel.type != "voice"; });
    channels_->list().set_heading(any_text ? tr("Text Channels") : QString { });

    if (guild == nullptr || !guild->state) {
        channels_->list().refilled(false);
        return;
    }

    bool selected = false;

    for (const auto& channel : guild->state->channels) {
        if (channel.type == "voice") {
            continue;
        }

        QString id = QString::fromStdString(channel.id);
        quint64 unread = guild->unread.value(id);
        auto* row = new QStandardItem { QString::fromStdString(channel.name) };

        row->setData(id, CHANNEL_ID);
        row->setData(TEXT_CHANNEL, CHANNEL_KIND);
        row->setData(unread, CHANNEL_UNREAD);
        row->setEditable(false);

        if (channel.topic) {
            row->setToolTip(QString::fromStdString(*channel.topic));
        }

        channel_model_->appendRow(row);
        selected = selected || id == channel_id_;
    }

    fill_voice_channels(*guild->state);
    channels_->list().refilled(true);

    if (!selected && pick_first_channel_ && channel_model_->rowCount() > 0 && channel_model_->index(0, 0).data(CHANNEL_KIND).toInt() == TEXT_CHANNEL) {
        pick_first_channel_ = false;
        select_channel(channel_model_->index(0, 0).data(CHANNEL_ID).toString());
    }
}

void ClientPage::fill_voice_channels(const core::GuildState& state)
{
    if (!std::ranges::any_of(state.channels, [](const core::Channel& channel) { return channel.type == "voice"; })) {
        return;
    }

    auto unselectable = [](QStandardItem* row, int kind) {
        row->setData(kind, CHANNEL_KIND);
        row->setEditable(false);
        row->setSelectable(false);
    };

    auto* heading = new QStandardItem { tr("Voice Channels").toUpper() };
    unselectable(heading, SECTION_HEADING);
    heading->setEnabled(false);
    channel_model_->appendRow(heading);

    const QList<VoiceMemberState>& states = voice_.states(origin_);
    bool here = voice_.in_call() && voice_.call_origin() == origin_;

    for (const auto& channel : state.channels) {
        if (channel.type != "voice") {
            continue;
        }

        QString id = QString::fromStdString(channel.id);
        auto* row = new QStandardItem { QString::fromStdString(channel.name) };
        row->setData(id, CHANNEL_ID);
        row->setData(voice_.in_channel(origin_, id) ? VOICE_IN_CALL : 0, VOICE_FLAGS);
        unselectable(row, VOICE_CHANNEL);
        channel_model_->appendRow(row);

        struct Present {
            QString name;
            const VoiceMemberState* voice;
            const core::Member* member;
        };

        std::vector<Present> present;

        for (const auto& voice : states) {
            if (voice.channel_id != id) {
                continue;
            }

            const core::Member* member = find_member(&state, voice.member_id.toStdString());
            present.push_back({ member != nullptr ? member_name(*member) : voice.member_id.left(8), &voice, member });
        }

        std::ranges::sort(present, [](const Present& a, const Present& b) { return a.name.compare(b.name, Qt::CaseInsensitive) < 0; });

        for (const auto& [name, voice, member] : present) {
            auto* entry = new QStandardItem { name };
            entry->setData(id, CHANNEL_ID);
            entry->setData(voice->member_id, MEMBER_ID);
            entry->setData(member != nullptr ? QString::fromStdString(member->issuer) : QString { }, MEMBER_ISSUER);
            entry->setData(member != nullptr && member->avatar ? QString::fromStdString(*member->avatar) : QString { }, MEMBER_AVATAR);

            int flags = (voice->self_mute ? VOICE_SELF_MUTE : 0) | (voice->self_deaf ? VOICE_SELF_DEAF : 0)
                | (voice->server_mute ? VOICE_SERVER_MUTE : 0) | (voice->camera ? VOICE_CAMERA : 0) | (voice->screen ? VOICE_SCREEN : 0)
                | (here && voice_.speaking(voice->member_id) ? VOICE_SPEAKING : 0);

            entry->setData(flags, VOICE_FLAGS);
            unselectable(entry, VOICE_MEMBER);
            channel_model_->appendRow(entry);
        }
    }
}

void ClientPage::update_speaking()
{
    bool here = voice_.in_call() && voice_.call_origin() == origin_;

    for (int row = 0; row < channel_model_->rowCount(); ++row) {
        QStandardItem* item = channel_model_->item(row);

        if (item->data(CHANNEL_KIND).toInt() == VOICE_MEMBER) {
            int flags = item->data(VOICE_FLAGS).toInt() & ~VOICE_SPEAKING;

            if (here && voice_.speaking(item->data(MEMBER_ID).toString())) {
                flags |= VOICE_SPEAKING;
            }

            if (flags != item->data(VOICE_FLAGS).toInt()) {
                item->setData(flags, VOICE_FLAGS);
            }
        } else if (item->data(CHANNEL_KIND).toInt() == VOICE_CHANNEL) {
            int flags = voice_.in_channel(origin_, item->data(CHANNEL_ID).toString()) ? VOICE_IN_CALL : 0;

            if (flags != item->data(VOICE_FLAGS).toInt()) {
                item->setData(flags, VOICE_FLAGS);
            }
        }
    }
}

void ClientPage::update_call()
{
    account_panel_->set_voice(voice_.muted(), voice_.deafened());

    if (!voice_.in_call()) {
        account_panel_->set_call({ });
        return;
    }

    const core::Channel* call_channel = find_channel(store_.find(voice_.call_origin()), voice_.call_channel());
    bool camera_allowed = call_channel != nullptr && call_channel->permissions.video;
    bool screen_allowed = call_channel != nullptr && call_channel->permissions.stream;

    auto [phase, text] = [&]() -> std::pair<const char*, QString> {
        switch (voice_.phase()) {
        case VoiceStore::Phase::CONNECTED:
            return { "connected", tr("Voice Connected") };
        case VoiceStore::Phase::RECONNECTING:
            return { "reconnecting", tr("Reconnecting…") };
        case VoiceStore::Phase::CONNECTING:
        case VoiceStore::Phase::IDLE:
            break;
        }

        return { "connecting", tr("Connecting…") };
    }();

    const GuildEntry* guild = store_.find(voice_.call_origin());
    QString channel = voice_.call_channel();

    if (call_channel != nullptr) {
        channel = QString::fromStdString(call_channel->name);
    }

    account_panel_->set_call({
        { QStringLiteral("phase"), QLatin1StringView { phase } },
        { QStringLiteral("text"), text },
        { QStringLiteral("where"), guild != nullptr ? QStringLiteral("%1 / %2").arg(channel, guild->name()) : channel },
        { QStringLiteral("camera"), voice_.camera() != core::LocalVideoState::OFF },
        { QStringLiteral("camera_tip"), camera_allowed ? QString { } : tr("You cannot use video in this channel") },
        { QStringLiteral("screen"), voice_.screen() != core::LocalVideoState::OFF },
        { QStringLiteral("screen_tip"), screen_allowed ? QString { } : tr("You cannot share your screen in this channel") },
    });
}

void ClientPage::show_presence()
{
    core::PresenceStatus status = presence_.reported();
    QString tooltip = presence_name(status);

    if (status != presence_.chosen()) {
        tooltip = tr("%1 (away)").arg(tooltip);
    }

    QString dot = [status] {
        switch (status) {
        case core::PresenceStatus::ONLINE:
            return QStringLiteral("online");
        case core::PresenceStatus::IDLE:
            return QStringLiteral("idle");
        case core::PresenceStatus::DO_NOT_DISTURB:
            return QStringLiteral("busy");
        case core::PresenceStatus::INVISIBLE:
        case core::PresenceStatus::OFFLINE:
            break;
        }

        return QStringLiteral("offline");
    }();

    account_panel_->set_account({
        { QStringLiteral("name"), account_name_ },
        { QStringLiteral("handle"), account_username_.isEmpty() ? QString { } : QStringLiteral("@") + account_username_ },
        { QStringLiteral("picture"), account_id_.isEmpty() ? QString { } : avatar_url(self_avatar_file_, account_name_, account_id_) },
        { QStringLiteral("presence"), account_id_.isEmpty() ? QString { } : dot },
        { QStringLiteral("presence_tip"), tr("%1 · Set status").arg(tooltip) },
    });
}

void ClientPage::choose_presence(QPoint corner)
{
    QMenu menu { this };
    auto* group = new QActionGroup { &menu };

    constexpr std::array STATUSES { core::PresenceStatus::ONLINE, core::PresenceStatus::IDLE, core::PresenceStatus::DO_NOT_DISTURB,
        core::PresenceStatus::INVISIBLE };

    for (core::PresenceStatus status : STATUSES) {
        qreal ratio = devicePixelRatioF();
        QPixmap dot { static_cast<int>(std::lround(16 * ratio)), static_cast<int>(std::lround(16 * ratio)) };
        dot.setDevicePixelRatio(ratio);
        dot.fill(Qt::transparent);

        {
            QPainter painter { &dot };
            // An avatar this size puts a 12-pixel dot in the middle of the icon.
            paint_presence(painter, QRectF { -16, -16, 30, 30 }, status, menu.palette().color(QPalette::Window));
        }

        QAction* action = menu.addAction(QIcon { dot }, presence_name(status));
        action->setCheckable(true);
        action->setChecked(status == presence_.chosen());
        group->addAction(action);

        connect(action, &QAction::triggered, this, [this, status] { presence_.choose(status); });

        if (status == core::PresenceStatus::DO_NOT_DISTURB) {
            action->setToolTip(tr("No notifications pop up"));
        } else if (status == core::PresenceStatus::INVISIBLE) {
            action->setToolTip(tr("Shown as offline to other members"));
        }
    }

    menu.setToolTipsVisible(true);
    menu.exec(corner - QPoint { 0, menu.sizeHint().height() });
}

void ClientPage::fill_members()
{
    bool keep_place = members_origin_ == origin_;
    members_origin_ = origin_;

    member_model_->clear();
    members_->list().set_note({ });

    const GuildEntry* guild = store_.find(origin_);

    if (guild == nullptr || !guild->state) {
        members_->list().refilled(false);
        return;
    }

    const core::GuildState& state = *guild->state;
    self_member_id_ = QString::fromStdString(state.self.id);

    // With presence, members are split into online and offline; without it, listed together.
    bool with_presence = presence_.status(origin_, self_member_id_).has_value();

    auto status_of = [&](const core::Member& member) {
        return presence_.status(origin_, QString::fromStdString(member.id)).value_or(core::PresenceStatus::OFFLINE);
    };

    std::vector<const core::Member*> online;
    std::vector<const core::Member*> offline;

    for (const auto& member : state.members) {
        if (with_presence && status_of(member) == core::PresenceStatus::OFFLINE) {
            offline.push_back(&member);
        } else {
            online.push_back(&member);
        }
    }

    auto add_group = [&](const QString& title, std::vector<const core::Member*>& members, bool dimmed) {
        if (members.empty()) {
            return;
        }

        std::ranges::sort(members, [](const core::Member* a, const core::Member* b) {
            return member_name(*a).compare(member_name(*b), Qt::CaseInsensitive) < 0;
        });

        auto* section = new QStandardItem { QStringLiteral("%1 — %2").arg(title.toUpper()).arg(members.size()) };
        section->setEditable(false);
        section->setSelectable(false);
        member_model_->appendRow(section);

        for (const core::Member* member : members) {
            auto* row = new QStandardItem { member_name(*member) };
            row->setData(QString::fromStdString(member->id), MEMBER_ID);
            row->setData(QString::fromStdString(member->issuer), MEMBER_ISSUER);
            row->setData(member->avatar ? QString::fromStdString(*member->avatar) : QString { }, MEMBER_AVATAR);
            row->setEditable(false);
            row->setSelectable(false);

            if (with_presence) {
                row->setData(static_cast<int>(status_of(*member)), MEMBER_PRESENCE);
            }

            QString tooltip = member->username ? QStringLiteral("@") + QString::fromStdString(*member->username) : QString::fromStdString(member->subject);

            if (member->is_owner) {
                tooltip += tr(" · owner");
            }

            row->setToolTip(tooltip);

            if (QColor color = role_color(&state, member); color.isValid() && !dimmed) {
                row->setData(color.name(), MEMBER_COLOR);
            }

            member_model_->appendRow(row);
        }
    };

    add_group(with_presence ? tr("Online") : tr("Members"), online, false);
    add_group(tr("Offline"), offline, true);

    if (!state.members_complete) {
        members_->list().set_note(tr("Only some members are shown."));
    }

    members_->list().refilled(keep_place);
}

void ClientPage::select_channel(const QString& channel_id)
{
    if (channel_id == channel_id_) {
        return;
    }

    current_tab()->show_channel(origin_, channel_id);
    channel_id_ = channel_id;
    channels_->list().set_current(channel_id);
    store_.set_current(origin_, channel_id);
    emit title_changed(current_tab()->full_title());
    emit channel_shown(origin_, channel_id_);
    emit tabs_changed();
}

} // namespace binguschat::ui
