// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "client_page.hpp"
#include "style.hpp"

#include "bridge.hpp"
#include "avatar.hpp"
#include "guild_rail.hpp"
#include "guild_store.hpp"
#include "message_model.hpp"
#include "message_view.hpp"
#include "notifications.hpp"

#include <QActionGroup>
#include <QApplication>
#include <QEvent>
#include <QFrame>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QHBoxLayout>
#include <QLabel>
#include <QListView>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QShortcut>
#include <QPixmapCache>
#include <QPainterPath>
#include <QStyledItemDelegate>
#include <QTabBar>
#include <QSplitter>
#include <QStackedWidget>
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

namespace binguschat::ui {

namespace {

    using namespace std::chrono_literals;

    // ViewGuild must come again within 10 minutes to keep the guild active; refresh well before.
    constexpr auto VIEW_INTERVAL = 4min;

    constexpr int CHANNEL_ID = Qt::UserRole + 1;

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

    // New tab: a plus, drawn like the gear.
    class PlusButton : public QToolButton {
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

            QColor color = palette().color(underMouse() ? QPalette::ButtonText : QPalette::PlaceholderText);
            double arm = std::min(width(), height()) * 0.22;
            QPointF middle = QRectF { rect() }.center();

            painter.setPen(QPen { color, std::max(1.5, arm * 0.28), Qt::SolidLine, Qt::RoundCap });
            painter.drawLine(middle - QPointF { arm, 0 }, middle + QPointF { arm, 0 });
            painter.drawLine(middle - QPointF { 0, arm }, middle + QPointF { 0, arm });
        }
    };

} // namespace

ClientPage::ClientPage(Bridge& bridge, GuildStore& store, QWidget* parent)
    : QWidget { parent }
    , bridge_ { bridge }
    , store_ { store }
    , open_channels_ { bridge }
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
    channels_->viewport()->installEventFilter(this);
    sidebar_list(channels_);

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

    auto* content_column = new QWidget { splitter_ };
    content_column->setMinimumWidth(240);

    // The tabs take the header: one fills it, several share it; then a new tab, then the members.
    auto* tab_header = new QWidget { content_column };

    tab_bar_ = new QTabBar { tab_header };
    tab_bar_->setObjectName("tabs");
    tab_bar_->setDocumentMode(true);
    tab_bar_->setExpanding(true);
    tab_bar_->setMovable(true);
    tab_bar_->setElideMode(Qt::ElideRight);
    tab_bar_->setUsesScrollButtons(true);
    tab_bar_->setDrawBase(false);
    tab_bar_->installEventFilter(this);

    auto* new_tab_button = new PlusButton { tab_header };
    new_tab_button->setObjectName("new_tab");
    new_tab_button->setAutoRaise(true);
    new_tab_button->setToolTip(tr("New Tab (Ctrl+T)"));

    members_button_ = new MembersButton { tab_header };
    members_button_->setObjectName("toggle_members");
    members_button_->setAutoRaise(true);
    members_button_->setCheckable(true);
    members_button_->setChecked(true);
    members_button_->setToolTip(tr("Member List (Ctrl+U)"));

    auto* tab_header_layout = new QHBoxLayout { tab_header };
    tab_header_layout->setContentsMargins(0, 0, 0, 0);
    tab_header_layout->setSpacing(2);
    tab_header_layout->addWidget(tab_bar_, 1, Qt::AlignBottom);
    tab_header_layout->addWidget(new_tab_button);
    tab_header_layout->addWidget(members_button_);

    content_splitter_ = new QSplitter { Qt::Horizontal, content_column };
    content_splitter_->setHandleWidth(1);

    tab_stack_ = new QStackedWidget { content_splitter_ };
    tab_stack_->setMinimumWidth(240);

    member_column_ = new QWidget { content_splitter_ };
    member_column_->setMinimumWidth(150);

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

    content_splitter_->addWidget(tab_stack_);
    content_splitter_->addWidget(member_column_);
    content_splitter_->setStretchFactor(0, 1);
    content_splitter_->setStretchFactor(1, 0);
    content_splitter_->setCollapsible(0, false);
    content_splitter_->setSizes({ 600, 200 });

    auto* header_box = header(content_column, tab_header);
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

    connect(new_tab_button, &QToolButton::clicked, this, &ClientPage::new_tab);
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

    for (int number = 1; number <= 9; ++number) {
        shortcut(QKeySequence { Qt::CTRL | static_cast<Qt::Key>(Qt::Key_0 + number) }, [this, number] {
            tab_bar_->setCurrentIndex(number == 9 ? tab_bar_->count() - 1 : std::min(number - 1, tab_bar_->count() - 1));
        });
    }

    connect(rail_, &GuildRail::guild_selected, this, &ClientPage::show_guild);
    connect(rail_, &GuildRail::add_requested, this, &ClientPage::join_requested);
    connect(&store_, &GuildStore::guild_changed, this, &ClientPage::guild_changed);

    connect(&store_, &GuildStore::guild_added, this, [this](const QString& origin) {
        if (origin_.isEmpty()) {
            rail_->select(origin);
        } else if (origin == origin_) {
            rail_->show_selected(origin);
        }
    });

    connect(&store_, &GuildStore::guild_removed, this, [this](const QString& origin) {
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
            QWidget* tab = tab_at(tab_bar_->count() - 1);
            tab_bar_->removeTab(tab_bar_->count() - 1);
            delete tab;
        }

        tab_bar_->setTabsClosable(false);
        tab_stack_->setCurrentIndex(0);
        current_tab()->show_channel({ }, { });
        blocker.unblock();

        follow_tab();
        emit tabs_changed();
    });

    connect(channels_->selectionModel(), &QItemSelectionModel::currentChanged, this, [this](const QModelIndex& current) {
        if (current.isValid()) {
            select_channel(current.data(CHANNEL_ID).toString());
        }
    });

    rail_->setContextMenuPolicy(Qt::CustomContextMenu);
    channels_->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(rail_, &QWidget::customContextMenuRequested, this, &ClientPage::show_guild_menu);
    connect(channels_, &QWidget::customContextMenuRequested, this, &ClientPage::show_channel_menu);

    add_tab({ }, { });
    follow_tab();
}

ClientPage::~ClientPage()
{
    // Before the open channels and drafts they use.
    while (tab_stack_->count() > 0) {
        delete tab_stack_->widget(0);
    }
}

bool ClientPage::eventFilter(QObject* watched, QEvent* event)
{
    if (event->type() != QEvent::MouseButtonRelease) {
        return QWidget::eventFilter(watched, event);
    }

    auto* mouse = static_cast<QMouseEvent*>(event);
    bool middle = mouse->button() == Qt::MiddleButton;
    bool control = mouse->button() == Qt::LeftButton && (mouse->modifiers() & Qt::ControlModifier);

    if (watched == tab_bar_ && middle) {
        if (int index = tab_bar_->tabAt(mouse->position().toPoint()); index >= 0) {
            close_tab(index);
            return true;
        }
    }

    if (watched == channels_->viewport() && (middle || control)) {
        if (QModelIndex index = channels_->indexAt(mouse->position().toPoint()); index.isValid()) {
            open_in_new_tab(origin_, index.data(CHANNEL_ID).toString());
            return true;
        }
    }

    return QWidget::eventFilter(watched, event);
}

void ClientPage::set_account(const AccountInfo& account)
{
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
    return !member_column_->isHidden();
}

void ClientPage::set_member_list_shown(bool shown)
{
    member_column_->setVisible(shown);

    QSignalBlocker blocker { members_button_ };
    members_button_->setChecked(shown);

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

void ClientPage::new_tab()
{
    ChannelTab* tab = add_tab(origin_, { });
    tab_bar_->setCurrentIndex(tab_stack_->indexOf(tab));
    emit tabs_changed();
}

void ClientPage::open_in_new_tab(const QString& origin, const QString& channel_id)
{
    ChannelTab* tab = add_tab(origin, channel_id);
    tab_bar_->setCurrentIndex(tab_bar_->count() - 1);
    static_cast<void>(tab);
    emit tabs_changed();
}

void ClientPage::close_current_tab()
{
    close_tab(tab_bar_->currentIndex());
}

QString ClientPage::saved_tabs() const
{
    QJsonArray tabs;

    for (int index = 0; index < tab_bar_->count(); ++index) {
        ChannelTab* tab = tab_at(index);
        tabs.append(QJsonArray { tab->origin(), tab->channel_id() });
    }

    QJsonObject saved { { QStringLiteral("tabs"), tabs }, { QStringLiteral("current"), tab_bar_->currentIndex() } };
    return QString::fromUtf8(QJsonDocument { saved }.toJson(QJsonDocument::Compact));
}

void ClientPage::restore_tabs(const QString& saved)
{
    QJsonObject object = QJsonDocument::fromJson(saved.toUtf8()).object();
    QJsonArray tabs = object.value(QStringLiteral("tabs")).toArray();

    if (tabs.isEmpty()) {
        return;
    }

    QSignalBlocker blocker { tab_bar_ };

    while (tab_bar_->count() > 0) {
        QWidget* tab = tab_stack_->widget(0);
        tab_bar_->removeTab(0);
        delete tab;
    }

    for (const QJsonValue& value : tabs) {
        QJsonArray pair = value.toArray();
        add_tab(pair.at(0).toString(), pair.at(1).toString());
    }

    int current = std::clamp(object.value(QStringLiteral("current")).toInt(), 0, tab_bar_->count() - 1);
    tab_bar_->setCurrentIndex(current);
    tab_stack_->setCurrentIndex(current);
    blocker.unblock();

    tab_bar_->setTabsClosable(tab_bar_->count() > 1);
    follow_tab();
}

ChannelTab* ClientPage::add_tab(const QString& origin, const QString& channel_id)
{
    auto* tab = new ChannelTab { bridge_, store_, open_channels_, *drafts_, *avatars_, tab_stack_ };
    tab->set_self_avatar(self_avatar_file_);
    tab->show_channel(origin, channel_id);

    connect(tab, &ChannelTab::title_changed, this, [this, tab] { update_tab(tab); });
    connect(tab, &ChannelTab::join_requested, this, &ClientPage::join_requested);
    connect(tab, &ChannelTab::status_message, this, &ClientPage::status_message);

    tab_stack_->addWidget(tab);

    QSignalBlocker blocker { tab_bar_ };
    int index = tab_bar_->addTab(tab->title());
    tab_bar_->setTabData(index, QVariant::fromValue(static_cast<QObject*>(tab)));
    tab_bar_->setTabsClosable(tab_bar_->count() > 1);
    update_tab(tab);

    return tab;
}

ChannelTab* ClientPage::tab_at(int index) const
{
    return qobject_cast<ChannelTab*>(tab_bar_->tabData(index).value<QObject*>());
}

void ClientPage::close_tab(int index)
{
    if (tab_bar_->count() <= 1 || index < 0 || index >= tab_bar_->count()) {
        return;
    }

    ChannelTab* tab = tab_at(index);
    tab_bar_->removeTab(index);
    delete tab;

    tab_bar_->setTabsClosable(tab_bar_->count() > 1);
    tab_selected(tab_bar_->currentIndex());
    emit tabs_changed();
}

void ClientPage::tab_selected(int index)
{
    ChannelTab* tab = tab_at(index);

    if (tab == nullptr) {
        return;
    }

    tab_stack_->setCurrentWidget(tab);
    follow_tab();
    emit tabs_changed();
}

void ClientPage::update_tab(ChannelTab* tab)
{
    for (int index = 0; index < tab_bar_->count(); ++index) {
        if (tab_at(index) == tab) {
            tab_bar_->setTabText(index, tab->title());
            tab_bar_->setTabToolTip(index, tab->full_title());
        }
    }

    if (tab == current_tab()) {
        emit title_changed(tab->full_title());
    }
}

void ClientPage::follow_tab()
{
    ChannelTab* tab = current_tab();

    if (tab == nullptr) {
        return;
    }

    QString origin = tab->origin();
    channel_id_ = tab->channel_id();
    pick_first_channel_ = false;

    if (origin != origin_) {
        origin_ = origin;
        rail_->show_selected(origin_);

        if (origin_.isEmpty()) {
            view_timer_->stop();
        } else {
            bridge_.view_guild(origin_);
            view_timer_->start();
        }
    }

    store_.set_current(origin_, channel_id_);
    guild_changed(origin_);
    emit title_changed(tab->full_title());

    if (!channel_id_.isEmpty()) {
        emit channel_shown(origin_, channel_id_);
    }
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
    }

    if (origin != origin_) {
        return;
    }

    const GuildEntry* guild = store_.find(origin);

    guild_name_->setText(guild ? guild->name() : tr("No guild"));
    guild_status_->setText(guild && guild->status == GuildEntry::Status::CACHED ? tr("Offline copy; updating…")
            : guild && !guild->failure.isEmpty()                                  ? guild->failure
                                                                                  : QString { });
    guild_status_->setVisible(!guild_status_->text().isEmpty());

    fill_channels();
    fill_members();
}

void ClientPage::fill_channels()
{
    const GuildEntry* guild = store_.find(origin_);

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

        if (id == channel_id_) {
            selected = row->index();
        }
    }

    if (selected.isValid()) {
        channels_->setCurrentIndex(selected);
        return;
    }

    channels_->setCurrentIndex({ });

    if (pick_first_channel_ && channel_model_->rowCount() > 0) {
        pick_first_channel_ = false;
        blocker.unblock();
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

    if (channel_id.isEmpty()) {
        return;
    }

    QMenu menu { this };
    menu.addAction(tr("Open in New &Tab"), this, [this, origin = origin_, channel_id] { open_in_new_tab(origin, channel_id); });

    if (notifications_ == nullptr) {
        menu.exec(channels_->viewport()->mapToGlobal(position));
        return;
    }

    // What the guild's setting comes to, which the channel follows by default.
    NotifyLevel guild = notifications_->guild_level(origin_);
    NotifyLevel inherited = guild == NotifyLevel::DEFAULT ? notifications_->default_level() : guild;

    menu.addSeparator();
    add_level_menu(menu, notifications_->channel_level(origin_, channel_id), inherited, tr("Like the &Guild (%1)"),
        [this, origin = origin_, channel_id](NotifyLevel level) { notifications_->set_channel_level(origin, channel_id, level); });
    menu.exec(channels_->viewport()->mapToGlobal(position));
}

} // namespace binguschat::ui
