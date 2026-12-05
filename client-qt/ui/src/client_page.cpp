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
#include "profile_card.hpp"
#include "screen_share_dialog.hpp"
#include "pins_panel.hpp"
#include "search_panel.hpp"
#include "search_query.hpp"
#include "settings_common.hpp"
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
#include <QLineEdit>
#include <QListView>
#include <QMenu>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QShortcut>
#include <QTabBar>
#include <QSplitter>
#include <QStackedWidget>
#include <QScrollBar>
#include <QStandardItemModel>
#include <QTimer>
#include <QToolButton>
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

    QFrame* vertical_line(QWidget* parent)
    {
        auto* line = new QFrame { parent };
        line->setFrameShape(QFrame::VLine);
        line->setFrameShadow(QFrame::Sunken);
        return line;
    }

    QLabel* bold_label(QWidget* parent)
    {
        auto* label = new QLabel { parent };
        label->setTextFormat(Qt::PlainText);
        QFont font = label->font();
        font = bold_font(font);
        label->setFont(font);
        return label;
    }

    // A compact header row with fixed height, like a toolbar, so both columns' headers line up.
    // The strips above the channels and the messages: one height, so they line up.
    constexpr int STRIP_HEIGHT = 28;

    QWidget* strip(QWidget* parent, QWidget* content, const char* name, int margin)
    {
        auto* box = new QWidget { parent };
        box->setObjectName(name);
        box->setAttribute(Qt::WA_StyledBackground);

        auto* layout = new QHBoxLayout { box };
        layout->setContentsMargins(margin, 0, margin, 0);
        layout->addWidget(content, 1);
        box->setFixedHeight(STRIP_HEIGHT);
        return box;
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

    auto* guild_header = new QWidget { channel_column };
    guild_name_ = bold_label(guild_header);

    guild_dot_ = new QLabel { guild_header };
    guild_dot_->setObjectName("guild_dot");
    guild_dot_->setFixedSize(8, 8);
    guild_dot_->hide();

    auto* guild_title = new QHBoxLayout;
    guild_title->setSpacing(6);
    guild_title->addWidget(guild_name_);
    guild_title->addWidget(guild_dot_);
    guild_title->addStretch();

    auto* guild_header_layout = new QVBoxLayout { guild_header };
    guild_header_layout->setContentsMargins(0, 0, 0, 0);
    guild_header_layout->setSpacing(0);
    guild_header_layout->addLayout(guild_title);

    channel_model_ = new QStandardItemModel { this };
    channels_ = new QListView { channel_column };
    channels_->setObjectName("channels");
    channels_->setModel(channel_model_);
    channels_->setFrameShape(QFrame::NoFrame);
    channels_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    channels_->viewport()->installEventFilter(this);
    sidebar_list(channels_);

    channels_->setItemDelegate(new ChannelDelegate { *avatars_,
        [this](const QString& member_id) { return member_id == self_member_id_ ? self_avatar_file_ : QString { }; }, channels_ });
    connect(avatars_, &AvatarStore::changed, channels_->viewport(), qOverload<>(&QWidget::update));

    channels_heading_ = muted_label({ }, channel_column);
    channels_heading_->setObjectName("channels_heading");
    channels_heading_->setText(tr("Text Channels").toUpper());
    channels_heading_->setFont(bold_font(channels_heading_->font()));
    channels_heading_->setContentsMargins(10, 10, 10, 3);

    auto* account = new QWidget { channel_column };
    account->setAttribute(Qt::WA_StyledBackground);
    account->setObjectName("account_bar");
    account_bar_ = account;
    account_avatar_ = new AvatarWidget { 24, account };
    account_avatar_->setObjectName("account_avatar");
    account_avatar_->setCursor(Qt::PointingHandCursor);
    account_avatar_->installEventFilter(this);
    account_name_ = bold_label(account);
    account_name_->setObjectName("account_name");
    account_handle_ = muted_label({ }, account);
    account_handle_->setObjectName("account_handle");

    // The names give way to the buttons when the column is narrow.
    account_name_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    account_handle_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);

    mute_button_ = new IconButton { QStringLiteral("mic"), account };
    mute_button_->setObjectName("mute");
    mute_button_->setCheckable(true);

    deafen_button_ = new IconButton { QStringLiteral("headphones"), account };
    deafen_button_->setObjectName("deafen");
    deafen_button_->setCheckable(true);

    auto* settings = new IconButton { QStringLiteral("settings"), account };
    settings->setObjectName("open_settings");
    settings->setToolTip(tr("User Settings"));

    auto* account_names = new QVBoxLayout;
    account_names->setSpacing(0);
    account_names->addWidget(account_name_);
    account_names->addWidget(account_handle_);

    auto* account_layout = new QHBoxLayout { account };
    account_layout->setContentsMargins(10, 8, 10, 8);
    account_layout->setSpacing(8);
    account_layout->addWidget(account_avatar_);
    account_layout->addLayout(account_names, 1);
    account_layout->addWidget(mute_button_);
    account_layout->addWidget(deafen_button_);
    account_layout->addWidget(settings);

    connect(settings, &QToolButton::clicked, this, &ClientPage::settings_requested);
    connect(mute_button_, &QToolButton::clicked, &voice_, &VoiceStore::toggle_muted);
    connect(deafen_button_, &QToolButton::clicked, &voice_, &VoiceStore::toggle_deafened);

    // Above the account: the call, while there is one.
    call_bar_ = new QWidget { channel_column };
    call_bar_->setAttribute(Qt::WA_StyledBackground);
    call_bar_->setObjectName("call_bar");

    call_state_ = bold_label(call_bar_);
    call_state_->setObjectName("call_state");
    call_where_ = muted_label({ }, call_bar_);
    call_where_->setObjectName("call_where");
    call_where_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);

    camera_button_ = new IconButton { QStringLiteral("video-off"), call_bar_ };
    camera_button_->setObjectName("call_camera");
    camera_button_->setCheckable(true);

    screen_button_ = new IconButton { QStringLiteral("monitor"), call_bar_ };
    screen_button_->setObjectName("call_screen");
    screen_button_->setCheckable(true);

    auto* disconnect_button = new IconButton { QStringLiteral("phone-off"), call_bar_ };
    disconnect_button->setObjectName("call_disconnect");
    disconnect_button->setToolTip(tr("Disconnect"));

    auto* call_text = new QVBoxLayout;
    call_text->setSpacing(0);
    call_text->addWidget(call_state_);
    call_text->addWidget(call_where_);

    auto* call_layout = new QHBoxLayout { call_bar_ };
    call_layout->setContentsMargins(10, 8, 10, 8);
    call_layout->setSpacing(8);
    call_layout->addLayout(call_text, 1);
    call_layout->addWidget(camera_button_);
    call_layout->addWidget(screen_button_);
    call_layout->addWidget(disconnect_button);
    call_bar_->hide();

    connect(disconnect_button, &QToolButton::clicked, &voice_, &VoiceStore::leave);
    connect(camera_button_, &QToolButton::clicked, &voice_, &VoiceStore::toggle_camera);
    connect(&voice_, &VoiceStore::camera_changed, this, &ClientPage::update_call);
    connect(screen_button_, &QToolButton::clicked, this, [this] { ScreenShareDialog::toggle(voice_, window()); });
    connect(&voice_, &VoiceStore::screen_changed, this, &ClientPage::update_call);

    // Guild operators need the account ID, not the username, to make someone an owner.
    account->setContextMenuPolicy(Qt::CustomContextMenu);

    connect(account, &QWidget::customContextMenuRequested, this, [this, account](QPoint position) {
        if (account_id_.isEmpty()) {
            return;
        }

        QMenu menu { this };
        menu.addAction(tr("Copy User &ID"), this, [this] { QApplication::clipboard()->setText(account_id_); });
        menu.exec(account->mapToGlobal(position));
    });

    auto* channel_layout = new QVBoxLayout { channel_column };
    channel_layout->setContentsMargins(0, 0, 0, 0);
    channel_layout->setSpacing(0);

    QWidget* guild_strip = strip(channel_column, guild_header, "guild_strip", 10);
    guild_strip->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(guild_strip, &QWidget::customContextMenuRequested, this,
        [this, guild_strip](QPoint position) { popup_guild_menu(origin_, guild_strip->mapToGlobal(position)); });

    channel_layout->addWidget(guild_strip);
    channel_layout->addWidget(separator(channel_column));
    channel_layout->addWidget(channels_heading_);
    channel_layout->addWidget(channels_, 1);
    channel_layout->addWidget(separator(channel_column));
    channel_layout->addWidget(call_bar_);
    channel_layout->addWidget(account);

    auto* content_column = new QWidget { splitter_ };

    // The header: history, the tabs and a new one, then the channel's tools.
    auto* tab_header = new QWidget { content_column };

    back_button_ = new IconButton { QStringLiteral("chevron-left"), tab_header };
    back_button_->setObjectName("back");
    back_button_->setToolTip(tr("Back (Alt+Left)"));

    forward_button_ = new IconButton { QStringLiteral("chevron-right"), tab_header };
    forward_button_->setObjectName("forward");
    forward_button_->setToolTip(tr("Forward (Alt+Right)"));

    auto* history = new QHBoxLayout;
    history->setSpacing(0);
    history->addWidget(back_button_);
    history->addWidget(forward_button_);

    tab_bar_ = new QTabBar { tab_header };
    tab_bar_->setObjectName("tabs");
    tab_bar_->setDocumentMode(true);
    tab_bar_->setExpanding(true);
    tab_bar_->setMovable(true);
    tab_bar_->setElideMode(Qt::ElideRight);
    tab_bar_->setUsesScrollButtons(false);
    tab_bar_->setDrawBase(false);
    tab_bar_->setStyle(new TabStyle { tab_bar_ });
    tab_bar_->setIconSize({ TAB_ICON, TAB_ICON });
    tab_bar_->installEventFilter(this);

    auto* new_tab_button = new IconButton { QStringLiteral("plus"), tab_header };
    new_tab_button->setObjectName("new_tab");
    new_tab_button->setToolTip(tr("New Tab (Ctrl+T)"));

    pins_button_ = new IconButton { QStringLiteral("pin"), tab_header };
    pins_button_->setObjectName("pins");
    pins_button_->setToolTip(tr("Pinned Messages"));
    pins_button_->setEnabled(false);

    members_button_ = new IconButton { QStringLiteral("sidebar"), tab_header };
    members_button_->setObjectName("toggle_members");
    members_button_->setCheckable(true);
    members_button_->setChecked(true);
    members_button_->setToolTip(tr("Member List (Ctrl+U)"));

    search_ = new QLineEdit { tab_header };
    search_->setObjectName("search");
    search_->setFixedHeight(24);
    search_->setMinimumWidth(120);
    search_->setMaximumWidth(200);
    search_->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    search_->installEventFilter(this);
    search_->setToolTip(tr("Search the messages of this guild. Press Enter to search, Escape to close.\n\n"
                           "from:name  messages by a member\n"
                           "mentions:name  messages that mention a member\n"
                           "in:#channel  messages in a channel\n"
                           "has:image or has:file  messages with pictures or files\n\n"
                           "Quotes keep names with spaces and exact phrases together: from:Lena \"good morning\".\n"
                           "OR and -word also work."));

    search_icon_ = search_->addAction(QIcon { }, QLineEdit::TrailingPosition);
    update_search_icon();

    auto* tabs_area = new QHBoxLayout;
    tabs_area->setSpacing(0);
    tabs_area->addWidget(vertical_line(tab_header));
    tabs_area->addWidget(new TabScroller { tab_bar_, tab_header }, 1);
    tabs_area->addWidget(vertical_line(tab_header));

    auto* tab_header_layout = new QHBoxLayout { tab_header };
    tab_header_layout->setContentsMargins(8, 0, 8, 0);
    tab_header_layout->setSpacing(6);
    tab_header_layout->addLayout(history);
    tab_header_layout->addSpacing(2);
    tab_header_layout->addLayout(tabs_area, 1);
    tab_header_layout->addWidget(new_tab_button);
    tab_header_layout->addSpacing(6);
    tab_header_layout->addWidget(pins_button_);
    tab_header_layout->addWidget(members_button_);
    tab_header_layout->addWidget(search_);

    content_splitter_ = new QSplitter { Qt::Horizontal, content_column };
    content_splitter_->setHandleWidth(1);

    tab_stack_ = new QStackedWidget { content_splitter_ };
    tab_stack_->setMinimumWidth(240);

    member_column_ = new QWidget { content_splitter_ };
    member_column_->setMinimumWidth(150);
    member_column_->setObjectName("member_column");
    member_column_->setAttribute(Qt::WA_StyledBackground);

    member_model_ = new QStandardItemModel { this };
    members_ = new QListView { member_column_ };
    members_->setObjectName("members");
    members_->setModel(member_model_);
    members_->setFrameShape(QFrame::NoFrame);
    members_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    members_->setSelectionMode(QAbstractItemView::NoSelection);
    members_->setFocusPolicy(Qt::NoFocus);
    members_->setUniformItemSizes(true);
    sidebar_list(members_);

    members_->setItemDelegate(new MemberDelegate { *avatars_,
        [this](const QString& member_id) { return member_id == self_member_id_ ? self_avatar_file_ : QString { }; }, members_ });
    members_->setIconSize({ MEMBER_AVATAR_SIDE, MEMBER_AVATAR_SIDE });
    connect(avatars_, &AvatarStore::changed, members_->viewport(), qOverload<>(&QWidget::update));

    members_->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(members_, &QWidget::customContextMenuRequested, this, &ClientPage::show_member_menu);

    // A click waits out the double-click interval, so a double click opens the window instead.
    connect(members_, &QAbstractItemView::doubleClicked, this, [this](const QModelIndex& index) {
        ++member_click_;

        if (QString member_id = index.data(MEMBER_ID).toString(); !member_id.isEmpty()) {
            open_profile(origin_, member_id);
        }
    });

    connect(members_, &QAbstractItemView::clicked, this, [this](const QModelIndex& index) {
        QString member_id = index.data(MEMBER_ID).toString();

        if (member_id.isEmpty()) {
            return;
        }

        QPoint anchor = members_->viewport()->mapToGlobal(members_->visualRect(index).topLeft());
        quint64 click = ++member_click_;

        QTimer::singleShot(QApplication::doubleClickInterval(), this, [this, click, member_id, anchor] {
            if (click == member_click_) {
                show_profile(origin_, member_id, anchor, true);
            }
        });
    });

    members_partial_ = muted_label({ }, member_column_);
    members_partial_->setText(tr("Only some members are shown."));
    members_partial_->setWordWrap(true);
    members_partial_->setContentsMargins(10, 4, 10, 6);
    members_partial_->hide();

    auto* member_layout = new QVBoxLayout { member_column_ };
    member_layout->setContentsMargins(0, 0, 0, 0);
    member_layout->setSpacing(0);
    member_layout->addSpacing(6);
    member_layout->addWidget(members_, 1);
    member_layout->addWidget(members_partial_);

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

    auto* header_box = strip(content_column, tab_header, "tab_strip", 0);

    auto* content_layout = new QVBoxLayout { content_column };
    content_layout->setContentsMargins(0, 0, 0, 0);
    content_layout->setSpacing(0);
    content_layout->addWidget(header_box);
    content_layout->addWidget(separator(content_column));
    content_layout->addWidget(content_splitter_, 1);

    splitter_->addWidget(channel_column);
    splitter_->addWidget(content_column);
    splitter_->setStretchFactor(0, 0);
    splitter_->setStretchFactor(1, 1);
    splitter_->setSizes({ 220, 800 });

    connect(members_button_, &QToolButton::toggled, this, [this](bool shown) {
        set_member_list_shown(shown);
        emit member_list_toggled(shown);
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

    connect(channels_, &QAbstractItemView::clicked, this, [this](const QModelIndex& index) {
        if (index.data(CHANNEL_KIND).toInt() == VOICE_CHANNEL) {
            QString channel_id = index.data(CHANNEL_ID).toString();
            voice_.join(origin_, channel_id);
            current_tab()->show_channel(origin_, channel_id);
            follow_tab();
            emit tabs_changed();
        }
    });

    connect(search_, &QLineEdit::returnPressed, this, &ClientPage::run_search);
    connect(search_, &QLineEdit::textChanged, this, &ClientPage::update_search_icon);

    // The cross ends the search, results and all; the magnifier only focuses the box.
    connect(search_icon_, &QAction::triggered, this, [this] {
        close_search();
        search_->setFocus();
    });

    connect(search_panel_, &SearchPanel::close_requested, this, &ClientPage::close_search);

    connect(search_panel_, &SearchPanel::message_chosen, this, &ClientPage::reveal_message);

    pins_panel_ = new PinsPanel { bridge_, store_, *avatars_, this };
    pins_panel_->hide();
    connect(pins_panel_, &PinsPanel::message_chosen, this, &ClientPage::reveal_message);
    connect(pins_button_, &QToolButton::clicked, this, &ClientPage::open_pins);

    connect(new_tab_button, &QToolButton::clicked, this, &ClientPage::new_tab);
    connect(back_button_, &QToolButton::clicked, this, &ClientPage::go_back);
    connect(forward_button_, &QToolButton::clicked, this, &ClientPage::go_forward);
    connect(tab_bar_, &QTabBar::currentChanged, this, &ClientPage::tab_selected);
    connect(tab_bar_, &QTabBar::tabCloseRequested, this, &ClientPage::close_tab);
    connect(tab_bar_, &QTabBar::tabMoved, this, &ClientPage::tabs_changed);

    auto shortcut = [this](const QKeySequence& keys, auto action) {
        auto* added = new QShortcut { keys, this };
        added->setContext(Qt::WindowShortcut);
        connect(added, &QShortcut::activated, this, action);
    };

    shortcut(QKeySequence { Qt::CTRL | Qt::Key_Tab }, [this] { tab_bar_->setCurrentIndex((tab_bar_->currentIndex() + 1) % tab_bar_->count()); });
    shortcut(QKeySequence { Qt::CTRL | Qt::SHIFT | Qt::Key_Backtab },
        [this] { tab_bar_->setCurrentIndex((tab_bar_->currentIndex() + tab_bar_->count() - 1) % tab_bar_->count()); });

    shortcut(QKeySequence { Qt::ALT | Qt::Key_Left }, &ClientPage::go_back);
    shortcut(QKeySequence { Qt::ALT | Qt::Key_Right }, &ClientPage::go_forward);

    for (int number = 1; number <= 9; ++number) {
        shortcut(QKeySequence { Qt::CTRL | static_cast<Qt::Key>(Qt::Key_0 + number) }, [this, number] {
            tab_bar_->setCurrentIndex(number == 9 ? tab_bar_->count() - 1 : std::min(number - 1, tab_bar_->count() - 1));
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

        for (int index = 0; index < tab_bar_->count(); ++index) {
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

        QSignalBlocker blocker { tab_bar_ };

        while (tab_bar_->count() > 1) {
            remove_tab(tab_bar_->count() - 1);
        }

        tab_bar_->setTabsClosable(false);
        select_tab(0);
        current_tab()->show_channel({ }, { });
        current_tab()->clear_history();
        blocker.unblock();

        follow_tab();
        emit tabs_changed();
    });

    connect(channels_->selectionModel(), &QItemSelectionModel::currentChanged, this, [this](const QModelIndex& current) {
        if (current.isValid() && current.data(CHANNEL_KIND).toInt() == TEXT_CHANNEL) {
            select_channel(current.data(CHANNEL_ID).toString());
        }
    });

    rail_->setContextMenuPolicy(Qt::CustomContextMenu);
    channels_->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(rail_, &QWidget::customContextMenuRequested, this, &ClientPage::show_guild_menu);
    connect(channels_, &QWidget::customContextMenuRequested, this, &ClientPage::show_channel_menu);

    add_tab({ }, { });
    follow_tab();
    update_call();
}

ClientPage::~ClientPage()
{
    // Before the open channels and drafts they use, those closed but not yet deleted included.
    qDeleteAll(findChildren<ChannelTab*>());
}

bool ClientPage::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == search_ && event->type() == QEvent::KeyPress && static_cast<QKeyEvent*>(event)->key() == Qt::Key_Escape) {
        close_search();
        return true;
    }

    if (event->type() != QEvent::MouseButtonRelease) {
        return QWidget::eventFilter(watched, event);
    }

    auto* mouse = static_cast<QMouseEvent*>(event);

    if (watched == account_avatar_ && mouse->button() == Qt::LeftButton) {
        choose_presence();
        return true;
    }
    bool middle = mouse->button() == Qt::MiddleButton;
    bool control = mouse->button() == Qt::LeftButton && (mouse->modifiers() & Qt::ControlModifier);

    if (watched == tab_bar_ && middle) {
        if (int index = tab_bar_->tabAt(mouse->position().toPoint()); index >= 0) {
            close_tab(index);
            return true;
        }
    }

    if (watched == channels_->viewport() && (middle || control)) {
        if (QModelIndex index = channels_->indexAt(mouse->position().toPoint()); index.isValid() && index.data(CHANNEL_KIND).toInt() == TEXT_CHANNEL) {
            open_in_new_tab(origin_, index.data(CHANNEL_ID).toString());
            return true;
        }
    }

    return QWidget::eventFilter(watched, event);
}

void ClientPage::set_account(const AccountInfo& account)
{
    account_id_ = account.id;
    account_avatar_->set_avatar(account.avatar_file, account.name(), account.id);
    account_name_->setText(account.name());
    account_handle_->setText(QStringLiteral("@") + account.username);

    self_avatar_file_ = account.avatar_file;

    for (int index = 0; index < tab_bar_->count(); ++index) {
        tab_at(index)->set_self_avatar(self_avatar_file_);
    }

    members_->viewport()->update();
}

bool ClientPage::member_list_shown() const
{
    return member_list_;
}

void ClientPage::set_member_list_shown(bool shown)
{
    member_list_ = shown;

    QSignalBlocker blocker { members_button_ };
    members_button_->setChecked(shown);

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

    SearchQuery query = parse_search(search_->text(), guild->state.get());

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
    search_->clear();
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

QListView* ClientPage::channels() const noexcept
{
    return channels_;
}

QListView* ClientPage::members() const noexcept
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

QTabBar* ClientPage::tabs() const noexcept
{
    return tab_bar_;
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

// The magnifier, or while there is text the cross that clears it, in the same place.
void ClientPage::update_search_icon()
{
    QString name = search_->text().isEmpty() ? QStringLiteral("search") : QStringLiteral("x");
    search_icon_->setIcon(feather_icon(name, 14, palette().color(QPalette::PlaceholderText), devicePixelRatioF()));
}

void ClientPage::changeEvent(QEvent* event)
{
    if (event->type() == QEvent::PaletteChange && search_icon_ != nullptr) {
        update_search_icon();
    }

    QWidget::changeEvent(event);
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
    for (int index = 0; index < tab_bar_->count(); ++index) {
        tab_at(index)->guild_changed(origin);

        if (tab_at(index)->origin() == origin) {
            update_tab_icon(index);
        }
    }

    if (origin == voice_.call_origin()) {
        update_call();
    }

    if (origin != origin_) {
        return;
    }

    const GuildEntry* guild = store_.find(origin);

    guild_name_->setText(guild ? guild->name() : tr("No guild"));
    show_connection(guild);
    search_->setPlaceholderText(guild ? tr("Search %1").arg(guild->name()) : tr("Search"));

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
            channels_->setCurrentIndex(channel_model_->index(row, 0));
            current_tab()->show_message(origin, channel_id, message_id, cursor);
            return;
        }
    }
}

void ClientPage::open_pins()
{
    if (pins_button_->isEnabled()) {
        pins_panel_->open(origin_, channel_id_, pins_button_);
    }
}

void ClientPage::update_pins_button()
{
    const core::Channel* channel = find_channel(store_.find(origin_), channel_id_);

    bool usable = channel != nullptr && channel->type != "voice" && channel->permissions.read_history;
    pins_button_->setEnabled(usable);

    if (!usable && pins_panel_->isVisible()) {
        pins_panel_->hide();
    }
}

void ClientPage::unread_changed(const QString& origin)
{
    for (int index = 0; index < tab_bar_->count(); ++index) {
        if (tab_at(index)->origin() == origin) {
            update_tab_icon(index);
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
            item->setFont(unread > 0 ? bold_font(channels_->font()) : channels_->font());
        }
    }
}

void ClientPage::show_connection(const GuildEntry* guild)
{
    guild_dot_->setVisible(guild != nullptr);

    if (guild == nullptr) {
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

    guild_dot_->setToolTip(tip);
    guild_dot_->setAccessibleName(tip);

    if (guild_dot_->property("connection").toString() != QLatin1StringView { name }) {
        guild_dot_->setProperty("connection", QLatin1StringView { name });
        guild_dot_->style()->unpolish(guild_dot_);
        guild_dot_->style()->polish(guild_dot_);
    }
}

void ClientPage::fill_channels()
{
    const GuildEntry* guild = store_.find(origin_);

    // The list is rebuilt whenever someone joins or leaves a call; the reader keeps their place.
    int scrolled = channels_->verticalScrollBar()->value();

    QSignalBlocker blocker { channels_->selectionModel() };
    channel_model_->clear();

    bool any_text = guild != nullptr && guild->state
        && std::ranges::any_of(guild->state->channels, [](const core::Channel& channel) { return channel.type != "voice"; });
    channels_heading_->setVisible(any_text);

    if (guild == nullptr || !guild->state) {
        return;
    }

    QModelIndex selected;

    for (const auto& channel : guild->state->channels) {
        if (channel.type == "voice") {
            continue;
        }

        QString id = QString::fromStdString(channel.id);
        quint64 unread = guild->unread.value(id);
        auto* row = new QStandardItem { QString::fromStdString(channel.name) };

        row->setData(id, CHANNEL_ID);
        row->setData(unread, CHANNEL_UNREAD);
        row->setEditable(false);

        if (channel.topic) {
            row->setToolTip(QString::fromStdString(*channel.topic));
        }

        if (unread > 0) {
            row->setFont(bold_font(channels_->font()));
        }

        channel_model_->appendRow(row);

        if (id == channel_id_) {
            selected = row->index();
        }
    }

    fill_voice_channels(*guild->state);

    if (selected.isValid()) {
        channels_->setCurrentIndex(selected);
        channels_->verticalScrollBar()->setValue(scrolled);
        return;
    }

    channels_->setCurrentIndex({ });

    if (pick_first_channel_ && channel_model_->rowCount() > 0 && channel_model_->index(0, 0).data(CHANNEL_KIND).toInt() == TEXT_CHANNEL) {
        pick_first_channel_ = false;
        blocker.unblock();
        channels_->setCurrentIndex(channel_model_->index(0, 0));
    }

    channels_->verticalScrollBar()->setValue(scrolled);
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
    bool muted = voice_.muted() || voice_.deafened();

    mute_button_->setChecked(muted);
    mute_button_->set_icon(muted ? QStringLiteral("mic-off") : QStringLiteral("mic"));
    mute_button_->setToolTip(muted ? tr("Unmute") : tr("Mute"));

    deafen_button_->setChecked(voice_.deafened());
    deafen_button_->set_icon(voice_.deafened() ? QStringLiteral("volume-x") : QStringLiteral("headphones"));
    deafen_button_->setToolTip(voice_.deafened() ? tr("Undeafen") : tr("Deafen"));

    call_bar_->setVisible(voice_.in_call());

    if (!voice_.in_call()) {
        return;
    }

    const core::Channel* call_channel = find_channel(store_.find(voice_.call_origin()), voice_.call_channel());
    bool camera_allowed = call_channel != nullptr && call_channel->permissions.video;
    bool camera = voice_.camera() != core::LocalVideoState::OFF;

    camera_button_->setEnabled(camera_allowed || camera);
    camera_button_->setChecked(camera);
    camera_button_->set_icon(camera ? QStringLiteral("video") : QStringLiteral("video-off"));
    camera_button_->setToolTip(!camera_allowed && !camera ? tr("You cannot use video in this channel") : camera ? tr("Turn Off Camera") : tr("Turn On Camera"));

    bool screen_allowed = call_channel != nullptr && call_channel->permissions.stream;
    bool screen = voice_.screen() != core::LocalVideoState::OFF;

    screen_button_->setEnabled(screen_allowed || screen);
    screen_button_->setChecked(screen);
    screen_button_->setToolTip(!screen_allowed && !screen ? tr("You cannot share your screen in this channel") : screen ? tr("Stop Sharing") : tr("Share Your Screen"));

    auto [name, text] = [&]() -> std::pair<const char*, QString> {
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

    call_state_->setText(text);

    if (call_state_->property("phase").toString() != QLatin1StringView { name }) {
        call_state_->setProperty("phase", QLatin1StringView { name });
        call_state_->style()->unpolish(call_state_);
        call_state_->style()->polish(call_state_);
    }

    const GuildEntry* guild = store_.find(voice_.call_origin());
    QString channel = voice_.call_channel();

    if (const core::Channel* found = find_channel(guild, channel)) {
        channel = QString::fromStdString(found->name);
    }

    QString where = guild != nullptr ? QStringLiteral("%1 / %2").arg(channel, guild->name()) : channel;
    call_where_->setText(where);
    call_where_->setToolTip(where);
}

void ClientPage::show_presence()
{
    core::PresenceStatus status = presence_.reported();
    account_avatar_->set_presence(status);

    QString tooltip = presence_name(status);

    if (status != presence_.chosen()) {
        tooltip = tr("%1 (away)").arg(tooltip);
    }

    account_avatar_->setToolTip(tr("%1 · Set status").arg(tooltip));
}

void ClientPage::choose_presence()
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
    menu.exec(account_avatar_->mapToGlobal(QPoint { 0, 0 }) - QPoint { 0, menu.sizeHint().height() });
}

void ClientPage::fill_members()
{
    int scrolled = members_origin_ == origin_ ? members_->verticalScrollBar()->value() : 0;
    members_origin_ = origin_;

    member_model_->clear();
    members_partial_->hide();

    const GuildEntry* guild = store_.find(origin_);

    if (guild == nullptr || !guild->state) {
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

    QFont section_font = members_->font();
    section_font = bold_font(section_font);
    section_font = scaled_font(section_font, 0.85);

    auto add_group = [&](const QString& title, std::vector<const core::Member*>& members, bool dimmed) {
        if (members.empty()) {
            return;
        }

        std::ranges::sort(members, [](const core::Member* a, const core::Member* b) {
            return member_name(*a).compare(member_name(*b), Qt::CaseInsensitive) < 0;
        });

        auto* section = new QStandardItem { QStringLiteral("%1 — %2").arg(title.toUpper()).arg(members.size()) };
        section->setFont(section_font);
        section->setEditable(false);
        section->setSelectable(false);
        member_model_->appendRow(section);

        for (const core::Member* member : members) {
            auto* row = new QStandardItem { member_name(*member) };
            row->setData(QString::fromStdString(member->id), MEMBER_ID);
            row->setData(QString::fromStdString(member->issuer), MEMBER_ISSUER);
            row->setData(member->avatar ? QString::fromStdString(*member->avatar) : QString { }, MEMBER_AVATAR);
            row->setEditable(false);

            if (with_presence) {
                row->setData(static_cast<int>(status_of(*member)), MEMBER_PRESENCE);
            }

            QString tooltip = member->username ? QStringLiteral("@") + QString::fromStdString(*member->username) : QString::fromStdString(member->subject);

            if (member->is_owner) {
                tooltip += tr(" · owner");
            }

            row->setToolTip(tooltip);

            if (QColor color = role_color(&state, member); color.isValid() && !dimmed) {
                row->setForeground(color);
            }

            member_model_->appendRow(row);
        }
    };

    add_group(with_presence ? tr("Online") : tr("Members"), online, false);
    add_group(tr("Offline"), offline, true);

    members_partial_->setVisible(!state.members_complete);

    // The view lays the rows out later by itself; the scroll range is only right after that.
    members_->doItemsLayout();
    members_->verticalScrollBar()->setValue(scrolled);
}

void ClientPage::select_channel(const QString& channel_id)
{
    if (channel_id == channel_id_) {
        return;
    }

    current_tab()->show_channel(origin_, channel_id);
    channel_id_ = channel_id;
    store_.set_current(origin_, channel_id);
    emit title_changed(current_tab()->full_title());
    emit channel_shown(origin_, channel_id_);
    emit tabs_changed();
}

} // namespace binguschat::ui
