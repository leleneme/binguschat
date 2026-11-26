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
#include "icons.hpp"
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
#include <QLineEdit>
#include <QListView>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QShortcut>
#include <QPixmapCache>
#include <QProxyStyle>
#include <QScrollArea>
#include <QScrollBar>
#include <QWheelEvent>
#include <QStyleFactory>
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
#include <utility>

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

    // Rows with some air around them, and a selection inset from the edges.
    class RowDelegate : public QStyledItemDelegate {
    public:
        using QStyledItemDelegate::QStyledItemDelegate;

        void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override
        {
            QStyleOptionViewItem inset = option;
            inset.rect.adjust(0, 0, 0, 0);
            QStyledItemDelegate::paint(painter, inset, index);
        }

        [[nodiscard]] QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override
        {
            QSize size = QStyledItemDelegate::sizeHint(option, index);
            return { size.width() + 12, size.height() + 6 };
        }
    };

    // A channel row: a muted "#", the name (semibold while unread), and the unread count in a badge.
    class ChannelDelegate : public RowDelegate {
    public:
        using RowDelegate::RowDelegate;

        void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override
        {
            QStyleOptionViewItem item = option;
            initStyleOption(&item, index);

            QString name = item.text;
            item.text.clear();

            const QWidget* widget = item.widget;
            QStyle* style = widget != nullptr ? widget->style() : QApplication::style();
            style->drawControl(QStyle::CE_ItemViewItem, &item, painter, widget);

            bool selected = item.state.testFlag(QStyle::State_Selected);
            QColor text = selected ? QColor { Qt::white } : item.palette.color(QPalette::Text);
            QColor glyph_color = selected ? QColor { 255, 255, 255, 217 } : item.palette.color(QPalette::PlaceholderText);
            QRectF area = QRectF { item.rect }.adjusted(10, 0, -8, 0);

            painter->save();
            painter->setRenderHint(QPainter::Antialiasing);

            if (quint64 unread = index.data(ClientPage::CHANNEL_UNREAD).toULongLong(); unread > 0) {
                QFont font = bold_font(item.font);
                font.setPixelSize(10);

                QString count = unread > 999 ? QStringLiteral("999+") : QString::number(unread);
                qreal width = std::max(18.0, QFontMetricsF { font }.horizontalAdvance(count) + 10.0);
                QRectF badge { area.right() - width, area.center().y() - 7.5, width, 15.0 };

                bool dark = item.palette.color(QPalette::Window).lightness() < 128;
                QColor fill = selected ? QColor { 255, 255, 255, 230 } : dark ? QColor { 255, 255, 255, 56 } : QColor { 0, 0, 0, 71 };

                painter->setPen(Qt::NoPen);
                painter->setBrush(fill);
                painter->drawRoundedRect(badge, 7.5, 7.5);
                painter->setFont(font);
                painter->setPen(selected ? item.palette.color(QPalette::Highlight) : QColor { Qt::white });
                painter->drawText(badge, Qt::AlignCenter, count);

                area.setRight(badge.left() - 6);
            }

            QRectF glyph { area.left(), area.top(), 14, area.height() };
            QFont regular = item.font;
            regular.setWeight(QFont::Normal);
            regular.setVariableAxis(QFont::Tag { "wght" }, 400.0F);
            painter->setFont(regular);
            painter->setPen(glyph_color);
            painter->drawText(glyph, Qt::AlignCenter, QStringLiteral("#"));

            area.setLeft(glyph.right() + 4);
            painter->setFont(item.font);
            painter->setPen(text);
            painter->drawText(area, Qt::AlignVCenter | Qt::AlignLeft, QFontMetrics { item.font }.elidedText(name, Qt::ElideRight, static_cast<int>(area.width())));

            painter->restore();
        }
    };

    // Under the style sheet, which cannot set the font's weight axis: its semibold (the current
    // tab's label) drawn with the axis set too.
    class TabStyle : public QProxyStyle {
    public:
        explicit TabStyle(QObject* parent)
            : QProxyStyle { QStyleFactory::create(QStringLiteral("Fusion")) }
        {
            setParent(parent);
        }

        void drawItemText(QPainter* painter, const QRect& rect, int flags, const QPalette& palette, bool enabled, const QString& text,
            QPalette::ColorRole role) const override
        {
            if (painter->font().weight() < QFont::DemiBold) {
                QProxyStyle::drawItemText(painter, rect, flags, palette, enabled, text, role);
                return;
            }

            painter->save();
            painter->setFont(bold_font(painter->font()));
            QProxyStyle::drawItemText(painter, rect, flags, palette, enabled, text, role);
            painter->restore();
        }
    };

    // The tabs, scrolled sideways once they no longer fit, with a thin bar over their bottom edge. The
    // wheel scrolls them, the current one is kept in view, and a tab dragged to either edge scrolls
    // them along.
    class TabScroller : public QScrollArea {
    public:
        TabScroller(QTabBar* tabs, QWidget* parent)
            : QScrollArea { parent }
            , tabs_ { tabs }
        {
            setObjectName("tab_scroll");
            setFrameShape(QFrame::NoFrame);
            setFocusPolicy(Qt::NoFocus);
            setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
            setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
            setWidgetResizable(true);
            setWidget(tabs);
            viewport()->setAutoFillBackground(false);
            tabs->installEventFilter(this);

            bar_ = new QScrollBar { Qt::Horizontal, this };
            bar_->setObjectName("tab_scroll_bar");
            bar_->hide();

            QScrollBar* inner = horizontalScrollBar();

            connect(inner, &QScrollBar::rangeChanged, this, [this](int minimum, int maximum) {
                bar_->setRange(minimum, maximum);
                bar_->setPageStep(viewport()->width());
                bar_->setVisible(maximum > minimum);
            });

            connect(inner, &QScrollBar::valueChanged, bar_, &QScrollBar::setValue);
            connect(bar_, &QScrollBar::valueChanged, inner, &QScrollBar::setValue);
            connect(tabs, &QTabBar::currentChanged, this, &TabScroller::show_current);

            drag_timer_ = new QTimer { this };
            drag_timer_->setInterval(16);
            connect(drag_timer_, &QTimer::timeout, this, &TabScroller::drag_scroll);
        }

        [[nodiscard]] QScrollBar* bar() const noexcept
        {
            return bar_;
        }

    protected:
        void resizeEvent(QResizeEvent* event) override
        {
            QScrollArea::resizeEvent(event);
            bar_->setGeometry(0, height() - BAR_HEIGHT, width(), BAR_HEIGHT);
            bar_->setPageStep(viewport()->width());
            bar_->raise();
            show_current();
        }

        bool eventFilter(QObject* watched, QEvent* event) override
        {
            if (watched != tabs_) {
                return QScrollArea::eventFilter(watched, event);
            }

            switch (event->type()) {
            case QEvent::Wheel: {
                auto* wheel = static_cast<QWheelEvent*>(event);
                QPoint delta = wheel->pixelDelta().isNull() ? wheel->angleDelta() / 4 : wheel->pixelDelta();
                QScrollBar* inner = horizontalScrollBar();
                inner->setValue(inner->value() - (delta.x() != 0 ? delta.x() : delta.y()));
                return true;
            }

            case QEvent::MouseButtonPress: {
                auto* mouse = static_cast<QMouseEvent*>(event);
                pressed_ = mouse->button() == Qt::LeftButton && tabs_->tabAt(mouse->position().toPoint()) >= 0;
                dragging_ = false;
                press_ = mouse->globalPosition();
                break;
            }

            case QEvent::MouseMove: {
                auto* mouse = static_cast<QMouseEvent*>(event);

                if (!pressed_ || !mouse->buttons().testFlag(Qt::LeftButton)) {
                    break;
                }

                cursor_ = mouse->globalPosition();
                dragging_ = dragging_ || (cursor_ - press_).manhattanLength() >= QApplication::startDragDistance();

                if (dragging_ && drag_step() != 0) {
                    drag_timer_->start();
                }

                break;
            }

            case QEvent::MouseButtonRelease:
                pressed_ = false;
                dragging_ = false;
                drag_timer_->stop();
                break;

            default:
                break;
            }

            return QScrollArea::eventFilter(watched, event);
        }

    private:
        static constexpr int BAR_HEIGHT = 4;
        static constexpr qreal DRAG_EDGE = 32;

        // Pixels per tick: faster the closer the cursor is to an edge, fastest past it.
        [[nodiscard]] int drag_step() const
        {
            qreal x = viewport()->mapFromGlobal(cursor_).x();
            qreal width = viewport()->width();
            qreal depth = x < DRAG_EDGE ? x - DRAG_EDGE : x > width - DRAG_EDGE ? x - (width - DRAG_EDGE) : 0;
            return static_cast<int>(std::clamp(depth / 3, -24.0, 24.0));
        }

        // The tab bar places the dragged tab from the cursor in its own coordinates, which change as
        // it scrolls: it is told where the cursor now is.
        void drag_scroll()
        {
            int step = drag_step();

            if (!dragging_ || step == 0) {
                drag_timer_->stop();
                return;
            }

            QScrollBar* inner = horizontalScrollBar();
            inner->setValue(inner->value() + step);

            QMouseEvent move { QEvent::MouseMove, tabs_->mapFromGlobal(cursor_), cursor_, Qt::NoButton, Qt::LeftButton,
                QGuiApplication::keyboardModifiers() };
            QApplication::sendEvent(tabs_, &move);
        }

        // After the tabs are laid out again.
        void show_current()
        {
            QTimer::singleShot(0, this, [this] {
                if (QRect tab = tabs_->tabRect(tabs_->currentIndex()); tab.isValid()) {
                    ensureVisible(tab.center().x(), tab.center().y(), tab.width() / 2 + 1, 0);
                }
            });
        }

        QTabBar* tabs_;
        QScrollBar* bar_ = nullptr;

        QTimer* drag_timer_ = nullptr;
        bool pressed_ = false;
        bool dragging_ = false;
        QPointF press_;
        QPointF cursor_;
    };

    // On each tab, beside its title, like a page's icon in a browser.
    constexpr int TAB_ICON = 22;

    QIcon guild_tab_icon(const GuildEntry* guild, qreal ratio, const QFont& font)
    {
        if (guild == nullptr) {
            return { };
        }

        int pixels = static_cast<int>(std::lround(TAB_ICON * ratio));
        QPixmap pixmap { pixels, pixels };
        pixmap.setDevicePixelRatio(ratio);
        pixmap.fill(Qt::transparent);

        QString key = guild->state ? QString::fromStdString(guild->state->guild_id) : guild->origin;
        QPainter painter { &pixmap };
        painter.setOpacity(guild->state ? 1.0 : 0.45);
        paint_guild_icon(painter, QRectF { 0, 0, TAB_ICON, TAB_ICON }, GuildRail::color_for(key), GuildRail::initials(guild->name()), font);
        painter.end();

        return QIcon { pixmap };
    }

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
    channel_column->setObjectName("channel_column");
    channel_column->setAttribute(Qt::WA_StyledBackground);

    auto* guild_header = new QWidget { channel_column };
    guild_name_ = bold_label(guild_header);
    guild_status_ = muted_label(guild_header);
    guild_status_->setWordWrap(true);
    guild_status_->hide();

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
    channels_->setItemDelegate(new ChannelDelegate { channels_ });

    channels_heading_ = muted_label(channel_column);
    channels_heading_->setObjectName("channels_heading");
    channels_heading_->setText(tr("Text Channels").toUpper());
    channels_heading_->setFont(bold_font(channels_heading_->font()));
    channels_heading_->setContentsMargins(10, 10, 10, 3);

    auto* account = new QWidget { channel_column };
    account->setAttribute(Qt::WA_StyledBackground);
    account->setObjectName("account_bar");
    account_avatar_ = new AvatarWidget { 24, account };
    account_avatar_->setObjectName("account_avatar");
    account_name_ = bold_label(account);
    account_name_->setObjectName("account_name");
    account_handle_ = muted_label(account);
    account_handle_->setObjectName("account_handle");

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
    account_layout->addWidget(settings);

    connect(settings, &QToolButton::clicked, this, &ClientPage::settings_requested);

    auto* channel_layout = new QVBoxLayout { channel_column };
    channel_layout->setContentsMargins(0, 0, 0, 0);
    channel_layout->setSpacing(0);
    channel_layout->addWidget(strip(channel_column, guild_header, "guild_strip", 10));
    channel_layout->addWidget(separator(channel_column));
    channel_layout->addWidget(channels_heading_);
    channel_layout->addWidget(channels_, 1);
    channel_layout->addWidget(separator(channel_column));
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

    auto* pins = new IconButton { QStringLiteral("bookmark"), tab_header };
    pins->setObjectName("pins");
    pins->setToolTip(tr("Pinned messages are not available yet."));
    pins->setEnabled(false);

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
    search_->setToolTip(tr("Search is not available yet."));
    search_->setEnabled(false);

    QColor search_color = palette().color(QPalette::PlaceholderText);
    search_icon_ = search_->addAction(feather_icon(QStringLiteral("search"), 12, search_color, devicePixelRatioF()), QLineEdit::LeadingPosition);

    auto* tab_header_layout = new QHBoxLayout { tab_header };
    tab_header_layout->setContentsMargins(8, 0, 8, 0);
    tab_header_layout->setSpacing(6);
    tab_header_layout->addLayout(history);
    tab_header_layout->addSpacing(2);
    tab_header_layout->addWidget(new TabScroller { tab_bar_, tab_header }, 1);
    tab_header_layout->addWidget(new_tab_button);
    tab_header_layout->addSpacing(6);
    tab_header_layout->addWidget(pins);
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
        current_tab()->clear_history();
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

    connect(tab, &ChannelTab::history_changed, this, [this, tab] {
        if (tab == current_tab()) {
            update_history();
        }
    });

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
    composer_focus_wanted_ = true;
    follow_tab();
    emit tabs_changed();
}

void ClientPage::update_tab(ChannelTab* tab)
{
    for (int index = 0; index < tab_bar_->count(); ++index) {
        if (tab_at(index) == tab) {
            tab_bar_->setTabText(index, tab->title());
            tab_bar_->setTabToolTip(index, tab->full_title());
            update_tab_icon(index);
        }
    }

    if (tab == current_tab()) {
        emit title_changed(tab->full_title());
        take_focus();
    }
}

void ClientPage::focus_composer()
{
    composer_focus_wanted_ = true;
    take_focus();
}

void ClientPage::take_focus()
{
    QWidget* focus = QApplication::focusWidget();
    QWidget* editor = current_tab()->composer()->editor();

    if (!editor->isVisible() || !editor->isEnabled()) {
        return;
    }

    if (std::exchange(composer_focus_wanted_, false) || focus == nullptr || !focus->isVisible()) {
        editor->setFocus();
    }
}

void ClientPage::update_tab_icon(int index)
{
    tab_bar_->setTabIcon(index, guild_tab_icon(store_.find(tab_at(index)->origin()), devicePixelRatioF(), font()));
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
    update_history();
    emit title_changed(tab->full_title());
    take_focus();

    if (!channel_id_.isEmpty()) {
        emit channel_shown(origin_, channel_id_);
    }
}

void ClientPage::go_back()
{
    if (current_tab()->can_go_back()) {
        current_tab()->go_back();
        follow_tab();
        emit tabs_changed();
    }
}

void ClientPage::go_forward()
{
    if (current_tab()->can_go_forward()) {
        current_tab()->go_forward();
        follow_tab();
        emit tabs_changed();
    }
}

void ClientPage::update_history()
{
    back_button_->setEnabled(current_tab()->can_go_back());
    forward_button_->setEnabled(current_tab()->can_go_forward());
}

void ClientPage::changeEvent(QEvent* event)
{
    if (event->type() == QEvent::PaletteChange && search_icon_ != nullptr) {
        search_icon_->setIcon(feather_icon(QStringLiteral("search"), 12, palette().color(QPalette::PlaceholderText), devicePixelRatioF()));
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

    if (origin != origin_) {
        return;
    }

    const GuildEntry* guild = store_.find(origin);

    guild_name_->setText(guild ? guild->name() : tr("No guild"));
    show_connection(guild);

    guild_status_->setText(guild && guild->status == GuildEntry::Status::CACHED ? tr("Offline copy; updating…")
            : guild && !guild->failure.isEmpty()                                  ? guild->failure
                                                                                  : QString { });
    guild_status_->setVisible(!guild_status_->text().isEmpty());
    search_->setPlaceholderText(guild ? tr("Search %1").arg(guild->name()) : tr("Search"));

    fill_channels();
    fill_members();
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

    QSignalBlocker blocker { channels_->selectionModel() };
    channel_model_->clear();
    channels_heading_->setVisible(guild != nullptr && guild->state && !guild->state->channels.empty());

    if (guild == nullptr || !guild->state) {
        return;
    }

    QModelIndex selected;

    for (const auto& channel : guild->state->channels) {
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
    section_font = bold_font(section_font);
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
