// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "pins_panel.hpp"

#include "guild_store.hpp"
#include "icons.hpp"
#include "message_card.hpp"
#include "style.hpp"

#include <QContextMenuEvent>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QScreen>
#include <QScrollArea>
#include <QScrollBar>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>

namespace binguschat::ui {

namespace {

    constexpr int WIDTH = 420;
    constexpr int MAX_HEIGHT = 560;
    constexpr int ICON = 16;

    // How close to the end of the list before the next page is asked for, in pixels.
    constexpr int PAGE_MARGIN = 300;

} // namespace

PinsPanel::PinsPanel(Bridge& bridge, GuildStore& store, AvatarStore& avatars, QWidget* parent)
    : QFrame { parent, Qt::Popup }
    , bridge_ { bridge }
    , store_ { store }
    , avatars_ { avatars }
{
    setObjectName("pins_panel");
    setAttribute(Qt::WA_StyledBackground);
    setFrameShape(QFrame::StyledPanel);

    auto* icon = new QLabel { this };
    icon->setPixmap(feather_pixmap(QStringLiteral("pin"), ICON, palette().color(QPalette::PlaceholderText), devicePixelRatioF()));

    auto* title = new QLabel { tr("Pinned Messages"), this };
    title->setFont(bold_font(title->font()));

    auto* head = new QHBoxLayout;
    head->setContentsMargins(12, 10, 12, 10);
    head->setSpacing(8);
    head->addWidget(icon);
    head->addWidget(title, 1);

    auto* line = new QFrame { this };
    line->setFrameShape(QFrame::HLine);
    line->setFrameShadow(QFrame::Sunken);

    auto* body = new QWidget;
    list_ = new QVBoxLayout { body };
    list_->setContentsMargins(0, 0, 0, 0);
    list_->setSpacing(0);

    status_ = new QLabel { body };
    status_->setObjectName("pins_status");
    status_->setAlignment(Qt::AlignCenter);
    status_->setWordWrap(true);
    status_->setMargin(16);
    status_->setForegroundRole(QPalette::PlaceholderText);
    list_->addWidget(status_);
    list_->addStretch(1);

    scroll_ = new QScrollArea { this };
    scroll_->setWidgetResizable(true);
    scroll_->setFrameShape(QFrame::NoFrame);
    scroll_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll_->setWidget(body);

    auto* layout = new QVBoxLayout { this };
    layout->setContentsMargins(1, 1, 1, 1);
    layout->setSpacing(0);
    layout->addLayout(head);
    layout->addWidget(line);
    layout->addWidget(scroll_, 1);

    connect(scroll_->verticalScrollBar(), &QScrollBar::valueChanged, this, &PinsPanel::load_more_if_near_end);
    connect(scroll_->verticalScrollBar(), &QScrollBar::rangeChanged, this, &PinsPanel::load_more_if_near_end);

    connect(&bridge_, &Bridge::pins_listed, this, [this](quint64 request, const QString&, const QString&, const QList<PinnedMessage>& pins, bool more) {
        if (request == pending_) {
            pending_ = 0;
            add_pins(pins, more);
        }
    });

    connect(&bridge_, &Bridge::pins_failed, this, [this](quint64 request, const QString&, const QString&, const QString& message) {
        if (request == pending_) {
            pending_ = 0;
            failure_ = message;
            update_status();
        }
    });

    // Live changes, only while a list is shown: the next opening fetches it again anyway.
    connect(&bridge_, &Bridge::message_pinned, this, [this](const QString& origin, const QString& channel_id, const PinnedMessage& pin) {
        if (loaded_ && origin == origin_ && channel_id == channel_id_) {
            remove(pin.message.id);
            insert(0, pin);
            update_status();
        }
    });

    connect(&bridge_, &Bridge::message_unpinned, this, [this](const QString& origin, const QString& channel_id, const QString& message_id) {
        if (origin == origin_ && channel_id == channel_id_) {
            remove(message_id);
            update_status();
        }
    });

    connect(&bridge_, &Bridge::pinned_message_edited, this, [this](const QString& origin, const QString& channel_id, const FoundMessage& message) {
        if (origin != origin_ || channel_id != channel_id_) {
            return;
        }

        auto found = std::ranges::find(entries_, message.id, &Entry::message_id);

        if (found == entries_.end()) {
            return;
        }

        int position = static_cast<int>(found - entries_.begin());
        PinnedMessage pin { .message = message, .cursor = { }, .pinned_by = { }, .pinned_at = { } };
        remove(message.id);
        insert(position, pin);
    });
}

void PinsPanel::open(const QString& origin, const QString& channel_id, QWidget* anchor)
{
    origin_ = origin;
    channel_id_ = channel_id;
    pending_ = 0;
    more_ = false;
    loaded_ = false;
    failure_.clear();
    last_cursor_.clear();

    while (!entries_.isEmpty()) {
        remove(entries_.front().message_id);
    }

    QRect available = anchor->screen() ? anchor->screen()->availableGeometry() : QRect { };
    QPoint corner = anchor->mapToGlobal(QPoint { anchor->width(), anchor->height() + 4 });
    int height = MAX_HEIGHT;

    if (QWidget* window = anchor->window()) {
        height = std::min(MAX_HEIGHT, window->height() - 80);
    }

    resize(WIDTH, std::max(200, height));
    QPoint top_left { corner.x() - width(), corner.y() };

    if (available.isValid()) {
        top_left.setX(std::clamp(top_left.x(), available.left(), std::max(available.left(), available.right() - width())));
    }

    move(top_left);
    request();
    show();
}

QString PinsPanel::origin() const
{
    return origin_;
}

QString PinsPanel::channel_id() const
{
    return channel_id_;
}

QString PinsPanel::status_text() const
{
    return status_->isVisible() ? status_->text() : QString { };
}

int PinsPanel::pin_count() const
{
    return static_cast<int>(entries_.size());
}

void PinsPanel::hideEvent(QHideEvent* event)
{
    pending_ = 0;
    QFrame::hideEvent(event);
}

void PinsPanel::request()
{
    failure_.clear();
    pending_ = bridge_.list_pins(origin_, channel_id_, last_cursor_);

    if (pending_ == 0) {
        failure_ = tr("The pinned messages could not be loaded.");
    }

    update_status();
}

void PinsPanel::add_pins(const QList<PinnedMessage>& pins, bool more)
{
    loaded_ = true;

    for (const PinnedMessage& pin : pins) {
        if (std::ranges::find(entries_, pin.message.id, &Entry::message_id) == entries_.end()) {
            insert(static_cast<int>(entries_.size()), pin);
        }
    }

    more_ = more && !pins.isEmpty();

    if (!pins.isEmpty()) {
        last_cursor_ = pins.back().cursor;
    }

    update_status();

    // A short page may not fill the list: the next one is needed to scroll at all.
    QTimer::singleShot(0, this, &PinsPanel::load_more_if_near_end);
}

void PinsPanel::insert(int position, const PinnedMessage& pin)
{
    const GuildEntry* guild = store_.find(origin_);
    auto* card = new MessageCard { pin.message, guild ? guild->state : nullptr, { }, avatars_, list_->parentWidget() };
    card->setContextMenuPolicy(Qt::CustomContextMenu);

    Entry entry { pin.message.id, pin.message.cursor, card };
    entries_.insert(position, entry);
    list_->insertWidget(position, card);

    connect(card, &MessageCard::clicked, this, [this, entry] {
        hide();
        emit message_chosen(origin_, channel_id_, entry.message_id, entry.message_cursor);
    });

    connect(card, &QWidget::customContextMenuRequested, this, [this, entry, card](QPoint point) { show_pin_menu(entry, card->mapToGlobal(point)); });
}

void PinsPanel::remove(const QString& message_id)
{
    auto found = std::ranges::find(entries_, message_id, &Entry::message_id);

    if (found == entries_.end()) {
        return;
    }

    MessageCard* card = found->card;
    entries_.erase(found);
    list_->removeWidget(card);
    card->deleteLater();
}

void PinsPanel::load_more_if_near_end()
{
    QScrollBar* bar = scroll_->verticalScrollBar();

    if (isVisible() && more_ && pending_ == 0 && failure_.isEmpty() && bar->value() >= bar->maximum() - PAGE_MARGIN) {
        request();
    }
}

void PinsPanel::show_pin_menu(const Entry& entry, QPoint global)
{
    QMenu menu { this };
    QColor muted = palette().color(QPalette::PlaceholderText);

    menu.addAction(feather_icon(QStringLiteral("pin"), ICON, muted, devicePixelRatioF()), tr("&Jump to Message"), this, [this, entry] {
        hide();
        emit message_chosen(origin_, channel_id_, entry.message_id, entry.message_cursor);
    });

    const GuildEntry* guild = store_.find(origin_);
    bool can_manage = false;

    if (guild != nullptr && guild->state) {
        auto channel = std::ranges::find(guild->state->channels, channel_id_.toStdString(), &core::Channel::id);
        can_manage = channel != guild->state->channels.end() && channel->permissions.manage_messages;
    }

    if (can_manage) {
        menu.addAction(feather_icon(QStringLiteral("pin-off"), ICON, muted, devicePixelRatioF()), tr("&Unpin Message"), this,
            [this, id = entry.message_id] { bridge_.pin_message(origin_, channel_id_, id, false); });
    }

    menu.exec(global);
}

void PinsPanel::update_status()
{
    QString text;

    if (!failure_.isEmpty()) {
        text = failure_;
    } else if (pending_ != 0) {
        text = tr("Loading…");
    } else if (loaded_ && entries_.isEmpty()) {
        text = tr("This channel has no pinned messages yet.");
    }

    status_->setText(text);
    status_->setVisible(!text.isEmpty());
}

} // namespace binguschat::ui
