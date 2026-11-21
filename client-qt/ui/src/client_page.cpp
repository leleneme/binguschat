// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "client_page.hpp"
#include "style.hpp"

#include "bridge.hpp"
#include "avatar.hpp"
#include "composer.hpp"
#include "guild_rail.hpp"
#include "guild_store.hpp"
#include "message_model.hpp"
#include "message_view.hpp"
#include "notifications.hpp"

#include <QActionGroup>
#include <QApplication>
#include <QClipboard>
#include <QEvent>
#include <QDesktopServices>
#include <QFrame>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QListView>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QPixmapCache>
#include <QPainterPath>
#include <QPushButton>
#include <QStyledItemDelegate>
#include <QSplitter>
#include <QStackedWidget>
#include <QStandardItemModel>
#include <QTimer>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <functional>
#include <map>
#include <ranges>

namespace binguschat::ui {

namespace {

    using namespace std::chrono_literals;

    // ViewGuild must come again within 10 minutes to keep the guild active; refresh well before.
    constexpr auto VIEW_INTERVAL = 4min;

    constexpr int CHANNEL_ID = Qt::UserRole + 1;

    // Typing pauses this long before the draft is saved.
    constexpr auto DRAFT_DELAY = 1s;

    QString draft_key(const QString& origin, const QString& channel_id)
    {
        return origin + QChar { u'\n' } + channel_id;
    }

    QFrame* separator(QWidget* parent)
    {
        auto* line = new QFrame { parent };
        line->setFrameShape(QFrame::HLine);
        line->setFrameShadow(QFrame::Sunken);
        return line;
    }

    QLabel* muted_label(QWidget* parent)
    {
        auto* label = new QLabel { parent };
        label->setTextFormat(Qt::PlainText);
        label->setForegroundRole(QPalette::PlaceholderText);
        return label;
    }

    QLabel* bold_label(QWidget* parent)
    {
        auto* label = new QLabel { parent };
        label->setTextFormat(Qt::PlainText);
        QFont font = label->font();
        font.setBold(true);
        label->setFont(font);
        return label;
    }

    // A compact header row with fixed height, like a toolbar, so both columns' headers line up.
    QWidget* header(QWidget* parent, QWidget* content)
    {
        auto* box = new QWidget { parent };
        auto* layout = new QHBoxLayout { box };
        layout->setContentsMargins(10, 0, 10, 0);
        layout->addWidget(content, 1);
        box->setFixedHeight(box->fontMetrics().height() * 2 + 8);
        return box;
    }

    // Rows with some air around them, and a selection inset from the edges.
    class RowDelegate : public QStyledItemDelegate {
    public:
        using QStyledItemDelegate::QStyledItemDelegate;

        void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override
        {
            QStyleOptionViewItem inset = option;
            inset.rect.adjust(4, 1, -4, -1);
            QStyledItemDelegate::paint(painter, inset, index);
        }

        [[nodiscard]] QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override
        {
            QSize size = QStyledItemDelegate::sizeHint(option, index);
            return { size.width() + 12, size.height() + 6 };
        }
    };

    // Member rows: who they are, for the avatar.
    constexpr int MEMBER_ID = Qt::UserRole + 2;
    constexpr int MEMBER_ISSUER = Qt::UserRole + 3;
    constexpr int MEMBER_AVATAR = Qt::UserRole + 4;
    constexpr int MEMBER_AVATAR_SIDE = 24;

    // The member list: each member with their avatar (initials until it arrives). Pictures are asked
    // for as rows are painted, so a long list fetches only what is scrolled into view.
    class MemberDelegate : public RowDelegate {
    public:
        // `own_picture` gives the account's picture for the user's own member (empty for anyone
        // else): it may be newer than the copy the guild has.
        MemberDelegate(AvatarStore& avatars, std::function<QString(const QString&)> own_picture, QObject* parent)
            : RowDelegate { parent }
            , avatars_ { avatars }
            , own_picture_ { std::move(own_picture) }
        {
        }

        [[nodiscard]] QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override
        {
            QSize size = RowDelegate::sizeHint(option, index);
            return { size.width(), std::max(size.height(), MEMBER_AVATAR_SIDE + 10) };
        }

    protected:
        void initStyleOption(QStyleOptionViewItem* option, const QModelIndex& index) const override
        {
            RowDelegate::initStyleOption(option, index);

            QString id = index.data(MEMBER_ID).toString();

            // A role heading: muted, in the colors of the theme as it is now.
            if (id.isEmpty()) {
                option->palette.setColor(QPalette::Text, option->palette.color(QPalette::PlaceholderText));
                return;
            }

            QString file = own_picture_(id);

            if (file.isEmpty()) {
                file = avatars_.file(index.data(MEMBER_ISSUER).toString(), index.data(MEMBER_AVATAR).toString());
            }

            qreal ratio = option->widget != nullptr ? option->widget->devicePixelRatioF() : 1.0;
            QString key = QStringLiteral("member-icon:%1:%2:%3:%4").arg(ratio).arg(id, file, option->text);
            QPixmap icon;

            if (!QPixmapCache::find(key, &icon)) {
                int pixels = static_cast<int>(std::lround(MEMBER_AVATAR_SIDE * ratio));
                icon = QPixmap { pixels, pixels };
                icon.setDevicePixelRatio(ratio);
                icon.fill(Qt::transparent);

                QPainter painter { &icon };
                paint_avatar(painter, QRectF { 0, 0, MEMBER_AVATAR_SIDE, MEMBER_AVATAR_SIDE }, avatar_pixmap(file, MEMBER_AVATAR_SIDE, ratio),
                    option->text, id);
                painter.end();
                QPixmapCache::insert(key, icon);
            }

            option->features |= QStyleOptionViewItem::HasDecoration;
            option->icon = QIcon { icon };
            option->decorationSize = { MEMBER_AVATAR_SIDE, MEMBER_AVATAR_SIDE };
        }

    private:
        AvatarStore& avatars_;
        std::function<QString(const QString&)> own_picture_;
    };

    // Side columns share the window's tone; their lists draw no background of their own. Roles,
    // not colors, so a theme change carries over.
    void sidebar_list(QAbstractItemView* view)
    {
        view->viewport()->setBackgroundRole(QPalette::Window);
        view->setItemDelegate(new RowDelegate { view });
    }

    // The settings button: a gear drawn here, in the text color, since icon themes name and draw
    // it differently (some have none, and a fallback could be anything).
    class GearButton : public QToolButton {
    public:
        using QToolButton::QToolButton;

        [[nodiscard]] QSize sizeHint() const override
        {
            int side = fontMetrics().height() + 10;
            return { side, side };
        }

    protected:
        void paintEvent(QPaintEvent* event) override
        {
            QToolButton::paintEvent(event);

            QPainter painter { this };
            painter.setRenderHint(QPainter::Antialiasing);

            QPointF middle = QRectF { rect() }.center();
            double outer = std::min(width(), height()) * 0.34;
            double body = outer * 0.74;

            QPainterPath gear;
            gear.addEllipse(middle, body, body);

            // Eight teeth around the body.
            for (int tooth = 0; tooth < 8; ++tooth) {
                QPainterPath shape;
                shape.addRoundedRect(QRectF { -outer * 0.19, -outer, outer * 0.38, outer - body * 0.6 }, 1, 1);

                QTransform turn;
                turn.translate(middle.x(), middle.y());
                turn.rotate(tooth * 45.0);
                gear = gear.united(turn.map(shape));
            }

            QPainterPath hole;
            hole.addEllipse(middle, outer * 0.3, outer * 0.3);

            QColor color = palette().color(underMouse() ? QPalette::ButtonText : QPalette::PlaceholderText);
            painter.fillPath(gear.subtracted(hole), color);
        }
    };

    // Shows and hides the member list: two people, drawn here like the gear, brighter while the list
    // is shown.
    class MembersButton : public QToolButton {
    public:
        using QToolButton::QToolButton;

        [[nodiscard]] QSize sizeHint() const override
        {
            int side = fontMetrics().height() + 12;
            return { side, side };
        }

    protected:
        void paintEvent(QPaintEvent* event) override
        {
            QToolButton::paintEvent(event);

            QPainter painter { this };
            painter.setRenderHint(QPainter::Antialiasing);

            double unit = std::min(width(), height()) / 24.0;
            QPointF middle = QRectF { rect() }.center();

            // One person: a head and the shoulders below it.
            auto person = [&](QPointF at, double scale) {
                QPainterPath shape;
                shape.addEllipse(at + QPointF { 0, -3.5 * unit * scale }, 2.6 * unit * scale, 2.6 * unit * scale);

                QPainterPath body;
                QRectF shoulders { at.x() - 4.6 * unit * scale, at.y() + 0.2 * unit * scale, 9.2 * unit * scale, 9 * unit * scale };
                body.moveTo(shoulders.left(), shoulders.top() + shoulders.height() / 2);
                body.arcTo(shoulders, 180, -180);
                body.closeSubpath();
                shape.addPath(body);
                return shape;
            };

            QColor color = palette().color(isChecked() || underMouse() ? QPalette::ButtonText : QPalette::PlaceholderText);

            // The one behind, then the one in front, with a gap between them in the background's color.
            painter.fillPath(person(middle + QPointF { 3.2 * unit, -0.6 * unit }, 0.85), color);
            painter.setPen(QPen { palette().color(QPalette::Base), 1.6 * unit });
            painter.setBrush(color);
            painter.drawPath(person(middle + QPointF { -2.2 * unit, 0.8 * unit }, 1.0));
        }
    };

} // namespace

ClientPage::ClientPage(Bridge& bridge, GuildStore& store, QWidget* parent)
    : QWidget { parent }
    , bridge_ { bridge }
    , store_ { store }
{
    rail_ = new GuildRail { store_, this };
    rail_->setObjectName("rail");

    splitter_ = new QSplitter { Qt::Horizontal, this };
    splitter_->setChildrenCollapsible(false);
    splitter_->setHandleWidth(1);

    // Channels: the guild's name on top, the channels, the account at the bottom.
    auto* channel_column = new QWidget { splitter_ };
    channel_column->setMinimumWidth(160);

    auto* guild_header = new QWidget { channel_column };
    guild_name_ = bold_label(guild_header);
    guild_status_ = muted_label(guild_header);
    guild_status_->setWordWrap(true);
    guild_status_->hide();

    auto* guild_header_layout = new QVBoxLayout { guild_header };
    guild_header_layout->setContentsMargins(0, 0, 0, 0);
    guild_header_layout->setSpacing(0);
    guild_header_layout->addWidget(guild_name_);
    guild_header_layout->addWidget(guild_status_);

    channel_model_ = new QStandardItemModel { this };
    channels_ = new QListView { channel_column };
    channels_->setObjectName("channels");
    channels_->setModel(channel_model_);
    channels_->setFrameShape(QFrame::NoFrame);
    channels_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    channels_->setUniformItemSizes(true);
    sidebar_list(channels_);

    // The account: avatar, name and handle, and the gear for the settings.
    auto* account = new QWidget { channel_column };
    account->setObjectName("account_bar");
    account_avatar_ = new AvatarWidget { 32, account };
    account_avatar_->setObjectName("account_avatar");
    account_name_ = bold_label(account);
    account_handle_ = muted_label(account);

    auto* settings = new GearButton { account };
    settings->setObjectName("open_settings");
    settings->setAutoRaise(true);
    settings->setToolTip(tr("User Settings"));

    auto* account_names = new QVBoxLayout;
    account_names->setSpacing(0);
    account_names->addWidget(account_name_);
    account_names->addWidget(account_handle_);

    auto* account_layout = new QHBoxLayout { account };
    account_layout->setContentsMargins(8, 6, 6, 6);
    account_layout->setSpacing(8);
    account_layout->addWidget(account_avatar_);
    account_layout->addLayout(account_names, 1);
    account_layout->addWidget(settings);

    connect(settings, &QToolButton::clicked, this, &ClientPage::settings_requested);

    auto* channel_layout = new QVBoxLayout { channel_column };
    channel_layout->setContentsMargins(0, 0, 0, 0);
    channel_layout->setSpacing(0);
    channel_layout->addWidget(header(channel_column, guild_header));
    channel_layout->addWidget(separator(channel_column));
    channel_layout->addWidget(channels_, 1);
    channel_layout->addWidget(separator(channel_column));
    channel_layout->addWidget(account);

    // Right of the channels: the channel's name and topic across the top, with the button for the
    // member list; below, the messages beside the members, which can be collapsed.
    auto* content_column = new QWidget { splitter_ };
    content_column->setMinimumWidth(240);

    auto* channel_header = new QWidget { content_column };
    channel_title_ = bold_label(channel_header);
    channel_topic_ = muted_label(channel_header);

    members_button_ = new MembersButton { channel_header };
    members_button_->setObjectName("toggle_members");
    members_button_->setAutoRaise(true);
    members_button_->setCheckable(true);
    members_button_->setChecked(true);
    members_button_->setToolTip(tr("Member List (Ctrl+U)"));

    auto* channel_header_layout = new QHBoxLayout { channel_header };
    channel_header_layout->setContentsMargins(0, 0, 0, 0);
    channel_header_layout->addWidget(channel_title_);
    channel_header_layout->addWidget(channel_topic_, 1);
    channel_header_layout->addWidget(members_button_);

    content_splitter_ = new QSplitter { Qt::Horizontal, content_column };
    content_splitter_->setHandleWidth(1);

    // The message area stands apart from the side columns, like a document beside its sidebars.
    auto* message_column = new QWidget { content_splitter_ };
    message_column->setMinimumWidth(240);
    message_column->setAutoFillBackground(true);
    message_column->setBackgroundRole(QPalette::Base);

    // Saved messages shown while loading, or why loading failed; above the messages.
    message_status_ = muted_label(message_column);
    message_status_->setObjectName("message_status");
    message_status_->setWordWrap(true);
    message_status_->setContentsMargins(16, 4, 16, 4);
    message_status_->hide();

    message_stack_ = new QStackedWidget { message_column };

    // Instead of messages: nothing to show yet, or why not.
    notice_page_ = new QWidget { message_stack_ };
    notice_ = muted_label(notice_page_);
    notice_->setObjectName("notice");
    notice_->setAlignment(Qt::AlignCenter);
    notice_->setWordWrap(true);

    notice_button_ = new QPushButton { notice_page_ };
    notice_button_->setObjectName("notice_button");
    notice_button_->hide();

    auto* notice_layout = new QVBoxLayout { notice_page_ };
    notice_layout->addStretch();
    notice_layout->addWidget(notice_);
    notice_layout->addWidget(notice_button_, 0, Qt::AlignCenter);
    notice_layout->addStretch();

    message_view_ = new MessageView { message_stack_ };
    message_view_->setObjectName("messages");

    // The message area's own tone, not the list's default.
    message_view_->viewport()->setBackgroundRole(QPalette::Base);

    message_stack_->addWidget(notice_page_);
    message_stack_->addWidget(message_view_);

    composer_ = new Composer { message_column };
    composer_->hide();

    auto* message_layout = new QVBoxLayout { message_column };
    message_layout->setContentsMargins(0, 0, 0, 0);
    message_layout->setSpacing(0);
    message_layout->addWidget(message_status_);
    message_layout->addWidget(message_stack_, 1);
    message_layout->addWidget(composer_);

    // Members, grouped by their highest role. No title: the role headings say what it is.
    member_column_ = new QWidget { content_splitter_ };
    member_column_->setMinimumWidth(150);

    member_model_ = new QStandardItemModel { this };
    // A flat list, like the channels: a tree view's rows get the style's own background.
    members_ = new QListView { member_column_ };
    members_->setObjectName("members");
    members_->setModel(member_model_);
    members_->setFrameShape(QFrame::NoFrame);
    members_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    members_->setSelectionMode(QAbstractItemView::NoSelection);
    members_->setFocusPolicy(Qt::NoFocus);
    members_->setUniformItemSizes(true);
    sidebar_list(members_);

    // Everyone's pictures, shared by the member list and the messages.
    avatars_ = new AvatarStore { bridge_, this };
    message_view_->set_avatars(avatars_);
    members_->setItemDelegate(new MemberDelegate { *avatars_,
        [this](const QString& member_id) { return member_id == self_member_id_ ? self_avatar_file_ : QString { }; }, members_ });
    members_->setIconSize({ MEMBER_AVATAR_SIDE, MEMBER_AVATAR_SIDE });
    connect(avatars_, &AvatarStore::changed, members_->viewport(), qOverload<>(&QWidget::update));

    members_partial_ = muted_label(member_column_);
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

    content_splitter_->addWidget(message_column);
    content_splitter_->addWidget(member_column_);
    content_splitter_->setStretchFactor(0, 1);
    content_splitter_->setStretchFactor(1, 0);
    content_splitter_->setCollapsible(0, false);
    content_splitter_->setSizes({ 600, 200 });

    // The header has the message area's tone, so it reads as the top of the conversation.
    auto* header_box = header(content_column, channel_header);
    header_box->setAutoFillBackground(true);
    header_box->setBackgroundRole(QPalette::Base);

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

    // The button, the View menu and dragging the divider all show or hide the same list.
    connect(members_button_, &QToolButton::toggled, this, [this](bool shown) {
        set_member_list_shown(shown);
        emit member_list_toggled(shown);
    });

    connect(content_splitter_, &QSplitter::splitterMoved, this, [this] {
        if (content_splitter_->sizes().value(1) == 0 && member_list_shown()) {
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

    connect(view_timer_, &QTimer::timeout, this, [this] {
        if (!origin_.isEmpty()) {
            bridge_.view_guild(origin_);
        }
    });

    draft_timer_ = new QTimer { this };
    draft_timer_->setSingleShot(true);
    draft_timer_->setInterval(DRAFT_DELAY);

    connect(draft_timer_, &QTimer::timeout, this, &ClientPage::save_draft);
    connect(composer_, &Composer::draft_changed, draft_timer_, qOverload<>(&QTimer::start));
    connect(composer_, &Composer::send_requested, this, &ClientPage::send);
    connect(composer_, &Composer::edit_requested, this, &ClientPage::edit);
    connect(composer_, &Composer::edit_last_requested, this, &ClientPage::edit_last);
    connect(composer_, &Composer::notice, this, &ClientPage::status_message);
    connect(&bridge_, &Bridge::draft_restored, this, &ClientPage::draft_restored);

    // Signing out on purpose forgets the drafts too.
    connect(&bridge_, &Bridge::signed_out, this, [this](const QString&, bool requested) {
        if (requested) {
            composer_->cancel_edit();
            composer_->set_draft({ });
            composer_->clear_files();
            drafts_.clear();
            draft_files_.clear();
            draft_timer_->stop();
        }
    });

    connect(rail_, &GuildRail::guild_selected, this, &ClientPage::show_guild);
    connect(rail_, &GuildRail::add_requested, this, &ClientPage::join_requested);
    connect(&store_, &GuildStore::guild_changed, this, &ClientPage::guild_changed);

    // The first guild to appear is shown when nothing is.
    connect(&store_, &GuildStore::guild_added, this, [this](const QString& origin) {
        if (origin_.isEmpty()) {
            rail_->select(origin);
        }
    });

    connect(&store_, &GuildStore::guild_removed, this, [this] {
        if (origin_.isEmpty() && !store_.origins().isEmpty()) {
            rail_->select(store_.origins().front());
        }
    });

    connect(channels_->selectionModel(), &QItemSelectionModel::currentChanged, this, [this](const QModelIndex& current) {
        if (current.isValid()) {
            select_channel(current.data(CHANNEL_ID).toString());
        }
    });

    connect(notice_button_, &QPushButton::clicked, this, [this] {
        if (origin_.isEmpty()) {
            emit join_requested();
        } else if (!open_failure_.isEmpty()) {
            open_channel();
            update_notice();
        } else {
            bridge_.refresh_guild(origin_);
        }
    });

    connect(&bridge_, &Bridge::channel_messages_changed, this, &ClientPage::messages_changed);
    connect(&bridge_, &Bridge::channel_messages_failed, this, &ClientPage::messages_failed);

    // Lost events may include messages: load the channel again.
    connect(&bridge_, &Bridge::events_dropped, this, [this] {
        if (!open_channel_.isEmpty()) {
            open_channel();
        }
    });

    connect(&bridge_, &Bridge::message_action_failed, this, [this](quint64 request, const QString& message) {
        if (deletes_.remove(request)) {
            emit status_message(tr("Could not delete the message: %1").arg(message));
        } else if (edits_.remove(request)) {
            emit status_message(tr("Could not edit the message: %1").arg(message));
        } else if (sends_.remove(request)) {
            emit status_message(tr("Could not send the message: %1").arg(message));
        }
    });

    connect(&bridge_, &Bridge::attachment_ready, this, [this](quint64 request, const QString& path) {
        if (downloads_.remove(request)) {
            QDesktopServices::openUrl(QUrl::fromLocalFile(path));
        }
    });

    connect(&bridge_, &Bridge::attachment_failed, this, [this](quint64 request, const QString& message) {
        if (auto name = downloads_.take(request); !name.isEmpty()) {
            emit status_message(tr("Could not download %1: %2").arg(name, message));
        }
    });

    connect(message_view_, &MessageView::older_requested, this, &ClientPage::request_older);
    connect(message_view_, &MessageView::attachment_clicked, this, &ClientPage::open_attachment);
    connect(message_view_, &QWidget::customContextMenuRequested, this, &ClientPage::show_message_menu);

    rail_->setContextMenuPolicy(Qt::CustomContextMenu);
    channels_->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(rail_, &QWidget::customContextMenuRequested, this, &ClientPage::show_guild_menu);
    connect(channels_, &QWidget::customContextMenuRequested, this, &ClientPage::show_channel_menu);

    show_guild({ });
}

void ClientPage::set_account(const AccountInfo& account)
{
    account_avatar_->set_avatar(account.avatar_file, account.name(), account.id);
    account_name_->setText(account.name());
    account_handle_->setText(QStringLiteral("@") + account.username);
    message_view_->set_self_avatar(account.avatar_file);

    self_avatar_file_ = account.avatar_file;
    members_->viewport()->update();
}

bool ClientPage::member_list_shown() const
{
    return !member_column_->isHidden();
}

void ClientPage::set_member_list_shown(bool shown)
{
    member_column_->setVisible(shown);

    QSignalBlocker blocker { members_button_ };
    members_button_->setChecked(shown);

    // Collapsed by dragging, it comes back at its usual width.
    if (shown && content_splitter_->sizes().value(1) == 0) {
        int total = content_splitter_->width();
        content_splitter_->setSizes({ std::max(240, total - 200), 200 });
    }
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
    return message_view_;
}

Composer* ClientPage::composer() const noexcept
{
    return composer_;
}

QString ClientPage::notice_text() const
{
    return message_stack_->currentWidget() == notice_page_ ? notice_->text() : QString { };
}

QString ClientPage::message_status() const
{
    return message_status_->isHidden() ? QString { } : message_status_->text();
}

void ClientPage::show_guild(const QString& origin)
{
    close_channel();
    origin_ = origin;
    channel_id_.clear();
    switch_draft();
    channel_model_->clear();
    member_model_->clear();

    if (origin.isEmpty()) {
        view_timer_->stop();
        store_.set_current({ }, { });
    } else {
        // Viewing makes the guild active: a live socket, and polling ranks it higher.
        bridge_.view_guild(origin);
        view_timer_->start();
        store_.set_current(origin, { });
    }

    guild_changed(origin);
}

void ClientPage::guild_changed(const QString& origin)
{
    if (origin != origin_) {
        return;
    }

    const GuildEntry* guild = store_.find(origin);

    guild_name_->setText(guild ? guild->name() : tr("No guild"));
    guild_status_->setText(guild && guild->status == GuildEntry::Status::CACHED ? tr("Offline copy; updating…")
            : guild && !guild->failure.isEmpty()                                  ? guild->failure
                                                                                  : QString { });
    guild_status_->setVisible(!guild_status_->text().isEmpty());

    // Names and colors in messages follow the guild's members.
    if (guild != nullptr && guild->state && !open_channel_.isEmpty()) {
        message_view_->set_guild(guild->state);
    }

    fill_channels();
    fill_members();
    update_notice();
}

void ClientPage::fill_channels()
{
    const GuildEntry* guild = store_.find(origin_);
    QString keep = channel_id_;

    // Rebuilding resets the selection; remember it and put it back without counting as a change.
    QSignalBlocker blocker { channels_->selectionModel() };
    channel_model_->clear();

    if (guild == nullptr || !guild->state) {
        return;
    }

    QModelIndex selected;

    for (const auto& channel : guild->state->channels) {
        QString id = QString::fromStdString(channel.id);
        quint64 unread = guild->unread.value(id);
        auto* row = new QStandardItem { QStringLiteral("# ") + QString::fromStdString(channel.name) };

        row->setData(id, CHANNEL_ID);
        row->setEditable(false);

        if (channel.topic) {
            row->setToolTip(QString::fromStdString(*channel.topic));
        }

        // Unread channels stand out in bold, as in a mail client's folder list.
        if (unread > 0) {
            QFont font = channels_->font();
            font.setBold(true);
            row->setFont(font);
            row->setText(row->text() + QStringLiteral("  (%1)").arg(unread));
        }

        channel_model_->appendRow(row);

        if (id == keep) {
            selected = row->index();
        }
    }

    if (selected.isValid()) {
        channels_->setCurrentIndex(selected);
        return;
    }

    // Nothing was selected (or it is gone): the first channel.
    blocker.unblock();
    channel_id_.clear();

    if (channel_model_->rowCount() > 0) {
        channels_->setCurrentIndex(channel_model_->index(0, 0));
    }
}

void ClientPage::fill_members()
{
    member_model_->clear();
    members_partial_->hide();

    const GuildEntry* guild = store_.find(origin_);

    if (guild == nullptr || !guild->state) {
        return;
    }

    const core::GuildState& state = *guild->state;
    self_member_id_ = QString::fromStdString(state.self.id);

    // Roles are ordered from highest to lowest; each member goes under the first role they hold.
    std::map<std::size_t, std::vector<const core::Member*>> groups;
    std::size_t everyone = state.roles.size();

    for (const auto& member : state.members) {
        std::size_t group = everyone;

        for (std::size_t i = 0; i < state.roles.size(); ++i) {
            const auto& role = state.roles[i];

            if (!role.is_everyone && std::ranges::contains(member.role_ids, role.id)) {
                group = i;
                break;
            }
        }

        groups[group].push_back(&member);
    }

    QFont section_font = members_->font();
    section_font.setBold(true);
    section_font = scaled_font(section_font, 0.85);

    for (auto& [group, members] : groups) {
        std::ranges::sort(members, [](const core::Member* a, const core::Member* b) {
            return member_name(*a).compare(member_name(*b), Qt::CaseInsensitive) < 0;
        });

        QString title = group == everyone ? tr("Members") : QString::fromStdString(state.roles[group].name);
        auto* section = new QStandardItem { QStringLiteral("%1 — %2").arg(title.toUpper()).arg(members.size()) };
        section->setFont(section_font);
        section->setEditable(false);
        section->setSelectable(false);
        member_model_->appendRow(section);

        int color = group == everyone ? 0 : state.roles[group].color;

        for (const core::Member* member : members) {
            auto* row = new QStandardItem { member_name(*member) };
            row->setData(QString::fromStdString(member->id), MEMBER_ID);
            row->setData(QString::fromStdString(member->issuer), MEMBER_ISSUER);
            row->setData(member->avatar ? QString::fromStdString(*member->avatar) : QString { }, MEMBER_AVATAR);
            row->setEditable(false);

            QString tooltip = member->username ? QStringLiteral("@") + QString::fromStdString(*member->username) : QString::fromStdString(member->subject);

            if (member->is_owner) {
                tooltip += tr(" · owner");
            }

            row->setToolTip(tooltip);

            if (color != 0) {
                row->setForeground(QColor::fromRgb(static_cast<QRgb>(color)));
            }

            member_model_->appendRow(row);
        }
    }

    members_partial_->setVisible(!state.members_complete);
}

void ClientPage::select_channel(const QString& channel_id)
{
    channel_id_ = channel_id;
    store_.set_current(origin_, channel_id);
    open_channel();
    update_notice();
    switch_draft();
    emit channel_shown(origin_, channel_id_);
}

AvatarStore* ClientPage::avatars() const noexcept
{
    return avatars_;
}

void ClientPage::show_channel(const QString& origin, const QString& channel_id)
{
    if (store_.find(origin) == nullptr) {
        return;
    }

    if (origin != origin_) {
        rail_->select(origin);
    }

    for (int row = 0; row < channel_model_->rowCount(); ++row) {
        if (channel_model_->item(row)->data(CHANNEL_ID).toString() == channel_id) {
            channels_->setCurrentIndex(channel_model_->index(row, 0));
        }
    }
}

void ClientPage::set_notifications(NotificationCenter* notifications)
{
    notifications_ = notifications;
}

namespace {

    // The Notifications submenu: the levels as choices, with what Default means here.
    void add_level_menu(QMenu& menu, NotifyLevel current, NotifyLevel inherited, const QString& default_label,
        const std::function<void(NotifyLevel)>& choose)
    {
        QMenu* levels = menu.addMenu(ClientPage::tr("&Notifications"));
        auto* group = new QActionGroup { levels };

        auto level_text = [](NotifyLevel level) {
            switch (level) {
            case NotifyLevel::ALL:
                return ClientPage::tr("All Messages");
            case NotifyLevel::MENTIONS:
                return ClientPage::tr("Only Mentions");
            case NotifyLevel::NOTHING:
                return ClientPage::tr("Nothing");
            case NotifyLevel::DEFAULT:
                break;
            }

            return QString { };
        };

        const std::array<std::pair<NotifyLevel, QString>, 4> choices = { {
            { NotifyLevel::DEFAULT, default_label.arg(level_text(inherited)) },
            { NotifyLevel::ALL, ClientPage::tr("&All Messages") },
            { NotifyLevel::MENTIONS, ClientPage::tr("Only &Mentions") },
            { NotifyLevel::NOTHING, ClientPage::tr("&Nothing") },
        } };

        for (const auto& [level, label] : choices) {
            QAction* action = levels->addAction(label);
            action->setCheckable(true);
            action->setChecked(level == current);
            group->addAction(action);
            QObject::connect(action, &QAction::triggered, levels, [choose, level] { choose(level); });

            if (level == NotifyLevel::DEFAULT) {
                levels->addSeparator();
            }
        }
    }

} // namespace

void ClientPage::show_guild_menu(QPoint position)
{
    QModelIndex index = rail_->indexAt(position);
    QString origin = index.data(GuildRail::ORIGIN).toString();

    if (origin.isEmpty() || notifications_ == nullptr) {
        return;
    }

    QMenu menu { this };
    add_level_menu(menu, notifications_->guild_level(origin), notifications_->default_level(), tr("&Default (%1)"),
        [this, origin](NotifyLevel level) { notifications_->set_guild_level(origin, level); });
    menu.exec(rail_->viewport()->mapToGlobal(position));
}

void ClientPage::show_channel_menu(QPoint position)
{
    QModelIndex index = channels_->indexAt(position);
    QString channel_id = index.data(CHANNEL_ID).toString();

    if (channel_id.isEmpty() || notifications_ == nullptr) {
        return;
    }

    // What the guild's setting comes to, which the channel follows by default.
    NotifyLevel guild = notifications_->guild_level(origin_);
    NotifyLevel inherited = guild == NotifyLevel::DEFAULT ? notifications_->default_level() : guild;

    QMenu menu { this };
    add_level_menu(menu, notifications_->channel_level(origin_, channel_id), inherited, tr("Like the &Guild (%1)"),
        [this, origin = origin_, channel_id](NotifyLevel level) { notifications_->set_channel_level(origin, channel_id, level); });
    menu.exec(channels_->viewport()->mapToGlobal(position));
}

void ClientPage::update_notice()
{
    const GuildEntry* guild = store_.find(origin_);
    const core::Channel* channel = nullptr;

    if (guild != nullptr && guild->state) {
        for (const auto& candidate : guild->state->channels) {
            if (QString::fromStdString(candidate.id) == channel_id_) {
                channel = &candidate;
            }
        }
    }

    channel_title_->setText(channel ? QStringLiteral("# ") + QString::fromStdString(channel->name) : QString { });
    channel_topic_->setText(channel && channel->topic ? QString::fromStdString(*channel->topic) : QString { });

    notice_button_->hide();

    // The composer is there as soon as a channel is, so the user can write while it loads.
    composer_->set_channel(guild != nullptr ? guild->state : GuildStatePtr { }, channel_id_);
    composer_->setVisible(channel != nullptr);

    if (origin_.isEmpty()) {
        notice_->setText(store_.origins().isEmpty() ? tr("You have not joined any guild yet.") : QString { });
        notice_button_->setText(tr("Join a Guild…"));
        notice_button_->setVisible(store_.origins().isEmpty());
    } else if (guild != nullptr && !guild->state && guild->status == GuildEntry::Status::FAILED) {
        notice_->setText(tr("Could not load %1.\n%2").arg(guild->name(), guild->failure));
        notice_button_->setText(tr("Try Again"));
        notice_button_->show();
    } else if (guild != nullptr && !guild->state) {
        notice_->setText(tr("Loading %1…").arg(guild->name()));
    } else if (guild != nullptr && guild->state->channels.empty()) {
        notice_->setText(tr("There are no channels you can see in this guild."));
    } else if (channel != nullptr && !open_failure_.isEmpty()) {
        notice_->setText(tr("Could not load messages.\n%1").arg(open_failure_));
        notice_button_->setText(tr("Try Again"));
        notice_button_->show();
    } else if (channel != nullptr) {
        notice_->setText(tr("Loading messages…"));
    } else {
        notice_->clear();
    }

    // Messages replace the notice once the channel's first snapshot is in.
    bool loaded = channel != nullptr && message_view_->messages()->messages() != nullptr;
    message_stack_->setCurrentWidget(loaded ? static_cast<QWidget*>(message_view_) : notice_page_);

    if (!loaded) {
        set_message_status({ });
    }

    QString title;

    if (guild != nullptr) {
        title = channel ? QStringLiteral("#%1 — %2").arg(QString::fromStdString(channel->name), guild->name()) : guild->name();
    }

    emit title_changed(title);
}

void ClientPage::open_channel()
{
    close_channel();

    if (origin_.isEmpty() || channel_id_.isEmpty()) {
        return;
    }

    open_origin_ = origin_;
    open_channel_ = channel_id_;

    if (const GuildEntry* guild = store_.find(origin_); guild != nullptr && guild->state) {
        message_view_->set_guild(guild->state);
    }

    // Opening again (after a failure, or lost events) reloads it.
    if (bridge_.open_channel(origin_, channel_id_) == 0) {
        open_failure_ = tr("Binguschat is busy. Try again.");
    }
}

void ClientPage::close_channel()
{
    if (!open_channel_.isEmpty()) {
        bridge_.close_channel(open_origin_, open_channel_);
    }

    open_origin_.clear();
    open_channel_.clear();
    older_request_ = 0;
    older_first_.clear();
    open_failure_.clear();
    message_view_->clear_messages();
    set_message_status({ });
}

void ClientPage::request_older()
{
    const ChannelMessagesPtr& shown = message_view_->messages()->messages();

    if (older_request_ != 0 || open_channel_.isEmpty() || !shown || !shown->has_older) {
        return;
    }

    older_first_ = shown->messages.empty() ? QString { } : QString::fromStdString(shown->messages.front().id);
    older_request_ = bridge_.load_older_messages(open_origin_, open_channel_);
}

void ClientPage::messages_changed(const ChannelMessagesPtr& messages)
{
    if (!messages || QString::fromStdString(messages->origin) != open_origin_ || QString::fromStdString(messages->channel_id) != open_channel_) {
        return;
    }

    // The page of history is in once the first message changed (live events can come first).
    QString first = messages->messages.empty() ? QString { } : QString::fromStdString(messages->messages.front().id);

    if (older_request_ != 0 && (first != older_first_ || !messages->has_older)) {
        older_request_ = 0;
    }

    open_failure_.clear();

    // Shown before the rows go in, so they are laid out at the view's real size.
    message_stack_->setCurrentWidget(message_view_);
    message_view_->set_messages(messages);
    update_notice();

    // The guild's own messages clear earlier notes about saved ones or failures.
    set_message_status(messages->cached ? tr("Showing saved messages while the guild answers…") : QString { });
}

void ClientPage::messages_failed(quint64 request, const QString& origin, const QString& channel_id, const QString& message)
{
    if (origin != open_origin_ || channel_id != open_channel_) {
        return;
    }

    if (request != 0 && request == older_request_) {
        older_request_ = 0;
        set_message_status(tr("Could not load older messages: %1").arg(message));
        return;
    }

    // With messages on screen (saved ones), they stay; otherwise the failure replaces them.
    if (message_view_->messages()->messages()) {
        set_message_status(tr("Could not load new messages: %1").arg(message));
    } else {
        open_failure_ = message;
        update_notice();
    }
}

void ClientPage::set_message_status(const QString& text)
{
    message_status_->setText(text);
    message_status_->setVisible(!text.isEmpty());
}

void ClientPage::show_message_menu(QPoint position)
{
    QModelIndex index = message_view_->indexAt(position);
    MessageModel* model = message_view_->messages();

    if (!index.isValid()) {
        return;
    }

    const MessageRow row = model->row(index.row());

    if (row.kind != MessageRow::Kind::MESSAGE && row.kind != MessageRow::Kind::PENDING) {
        return;
    }

    // Like a file manager: right-clicking outside the selection selects the clicked row.
    if (!message_view_->selectionModel()->isSelected(index)) {
        message_view_->selectionModel()->select(index, QItemSelectionModel::ClearAndSelect);
        message_view_->setCurrentIndex(index);
    }

    QMenu menu { this };

    if (!row.deleted) {
        menu.addAction(tr("&Copy Text"), QKeySequence::Copy, this, [this] {
            QGuiApplication::clipboard()->setText(message_view_->selected_text());
        });

        for (const AttachmentRow& attachment : row.attachments) {
            if (!attachment.id.isEmpty()) {
                menu.addAction(tr("&Open “%1”").arg(attachment.filename), this, [this, attachment] {
                    open_attachment(attachment.id, attachment.filename);
                });
            }
        }
    }

    if (row.kind == MessageRow::Kind::PENDING) {
        menu.addSeparator();

        if (row.failed) {
            menu.addAction(tr("&Retry Sending"), this, [this, id = row.id] { bridge_.retry_message(id); });
            menu.addAction(tr("&Discard"), this, [this, id = row.id] { bridge_.discard_message(id); });
        } else {
            menu.addAction(tr("&Cancel Sending"), this, [this, id = row.id] { bridge_.discard_message(id); });
        }
    }

    // Deleting: the user's own messages, or anyone's with manage_messages in this channel.
    bool can_manage = false;

    if (const GuildEntry* guild = store_.find(open_origin_); guild != nullptr && guild->state) {
        for (const auto& channel : guild->state->channels) {
            if (QString::fromStdString(channel.id) == open_channel_) {
                can_manage = channel.permissions.manage_messages;
            }
        }
    }

    if (row.kind == MessageRow::Kind::MESSAGE) {
        menu.addSeparator();
        menu.addAction(tr("Copy Message &ID"), this, [id = row.id] { QGuiApplication::clipboard()->setText(id); });

        if (row.own && !row.deleted && composer_->isVisible()) {
            menu.addAction(tr("&Edit Message"), this, [this, id = row.id] { start_edit(id); });
        }

        if (!row.deleted && (row.own || can_manage)) {
            menu.addAction(tr("&Delete Message…"), this, [this, id = row.id, own = row.own] {
                QString question = own ? tr("Delete this message? Everyone will see that it was deleted.")
                                       : tr("Delete this message for everyone? Everyone will see that it was deleted.");

                if (QMessageBox::question(this, tr("Delete Message"), question, QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel)
                    != QMessageBox::Yes) {
                    return;
                }

                if (quint64 request = bridge_.delete_message(open_origin_, open_channel_, id); request != 0) {
                    deletes_.insert(request);
                }
            });
        }
    }

    menu.exec(message_view_->viewport()->mapToGlobal(position));
}

void ClientPage::open_attachment(const QString& attachment_id, const QString& filename)
{
    // Attachments need the guild session, so the core downloads them; the file opens once it is in.
    if (quint64 request = bridge_.fetch_attachment(open_origin_, attachment_id); request != 0) {
        downloads_.insert(request, filename);
        emit status_message(tr("Downloading %1…").arg(filename));
    }
}

void ClientPage::save_draft()
{
    draft_timer_->stop();

    if (draft_channel_.isEmpty()) {
        return;
    }

    QString key = draft_key(draft_origin_, draft_channel_);
    QStringList files = composer_->files();

    if (files.isEmpty()) {
        draft_files_.remove(key);
    } else {
        draft_files_.insert(key, files);
    }

    QString content = composer_->draft();

    if (content == drafts_.value(key)) {
        return;
    }

    if (content.isEmpty()) {
        drafts_.remove(key);
    } else {
        drafts_.insert(key, content);
    }

    bridge_.save_draft(draft_origin_, draft_channel_, content);
}

void ClientPage::switch_draft()
{
    if (draft_origin_ == origin_ && draft_channel_ == channel_id_) {
        return;
    }

    // An edit belongs to the channel it started in.
    composer_->cancel_edit();
    save_draft();

    draft_origin_ = origin_;
    draft_channel_ = channel_id_;

    QString key = draft_key(origin_, channel_id_);
    composer_->set_draft(channel_id_.isEmpty() ? QString { } : drafts_.value(key));
    composer_->clear_files();
    composer_->add_files(draft_files_.value(key));
}

void ClientPage::draft_restored(const QString& origin, const QString& channel_id, const QString& content)
{
    if (content.isEmpty()) {
        return;
    }

    drafts_.insert(draft_key(origin, channel_id), content);

    // Restored after the channel was selected: show it unless the user started typing.
    if (origin == draft_origin_ && channel_id == draft_channel_ && composer_->draft().isEmpty() && !composer_->editing()) {
        composer_->set_draft(content);
    }
}

void ClientPage::send(const QString& content, const QStringList& files)
{
    if (origin_.isEmpty() || channel_id_.isEmpty()) {
        return;
    }

    quint64 request = bridge_.send_message(origin_, channel_id_, content, files);

    if (request == 0) {
        emit status_message(tr("Binguschat is busy. Try again."));
        return;
    }

    sends_.insert(request);

    // The composer empties next, which saves the empty draft after a pause; the user sees their
    // message arrive at the bottom.
    message_view_->scroll_to_bottom();
}

void ClientPage::edit(const QString& message_id, const QString& content, int revision)
{
    if (open_channel_.isEmpty()) {
        return;
    }

    if (quint64 request = bridge_.edit_message(open_origin_, open_channel_, message_id, content, revision); request != 0) {
        edits_.insert(request);
    } else {
        emit status_message(tr("Binguschat is busy. Try again."));
    }
}

void ClientPage::start_edit(const QString& message_id)
{
    const ChannelMessagesPtr& shown = message_view_->messages()->messages();

    if (!shown) {
        return;
    }

    auto found = std::ranges::find(shown->messages, message_id.toStdString(), &core::Message::id);

    if (found == shown->messages.end() || found->deleted) {
        return;
    }

    composer_->start_edit(message_id, QString::fromStdString(found->content.value_or("")), found->revision);

    // The message being edited stays marked while the composer has it.
    if (int row = message_view_->messages()->find(QStringLiteral("m:") + message_id); row >= 0) {
        QModelIndex index = message_view_->model()->index(row, 0);
        message_view_->selectionModel()->select(index, QItemSelectionModel::ClearAndSelect);
        message_view_->scrollTo(index);
    }
}

void ClientPage::edit_last()
{
    const ChannelMessagesPtr& shown = message_view_->messages()->messages();
    const GuildEntry* guild = store_.find(open_origin_);

    if (!shown || guild == nullptr || !guild->state) {
        return;
    }

    const std::string& self = guild->state->self.id;

    for (const auto& message : std::views::reverse(shown->messages)) {
        if (message.author_member_id == self && !message.deleted) {
            start_edit(QString::fromStdString(message.id));
            return;
        }
    }
}

} // namespace binguschat::ui
