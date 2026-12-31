// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "pins_panel.hpp"

#include "message_list.hpp"

#include "context_menu.hpp"
#include "found_panel.hpp"
#include "guild_store.hpp"
#include "message_view.hpp"


#include <algorithm>
#include <utility>

namespace binguschat::ui {

PinsPanel::PinsPanel(Bridge& bridge, GuildStore& store, AvatarStore& avatars, ToScreen to_screen, QObject* parent)
    : QObject { parent }
    , bridge_ { bridge }
    , store_ { store }
    , panel_ { new FoundPanel { qtTrId("pins.pinned_messages"), QStringLiteral("pin"), true, this } }
    , view_ { new MessageView { std::move(to_screen), true, this } }
{
    view_->set_avatars(&avatars);

    connect(panel_, &FoundPanel::close_requested, this, [this] { set_shown(false); });
    connect(view_, &MessageView::message_chosen, this, &PinsPanel::choose);
    connect(view_, &MessageView::menu_requested, this, [this](const QString& key, const QString&, QPoint global) {
        if (key.startsWith(QStringLiteral("m:"))) {
            show_pin_menu(key.mid(2), global);
        }
    });

    connect(view_, &MessageView::newer_requested, this, [this] {
        if (shown_ && more_ && pending_ == 0 && failure_.isEmpty()) {
            request();
        }
    });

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
            refresh();
        }
    });

    // Live changes, only while a list is shown: the next opening fetches it again anyway.
    connect(&bridge_, &Bridge::message_pinned, this, [this](const QString& origin, const QString& channel_id, const PinnedMessage& pin) {
        if (loaded_ && origin == origin_ && channel_id == channel_id_) {
            remove(pin.message.id);
            pins_.prepend(pin.message);
            refresh();
        }
    });

    connect(&bridge_, &Bridge::message_unpinned, this, [this](const QString& origin, const QString& channel_id, const QString& message_id) {
        if (origin == origin_ && channel_id == channel_id_) {
            remove(message_id);
            refresh();
        }
    });

    connect(&bridge_, &Bridge::pinned_message_edited, this, [this](const QString& origin, const QString& channel_id, const FoundMessage& message) {
        if (origin != origin_ || channel_id != channel_id_) {
            return;
        }

        auto found = std::ranges::find(pins_, message.id, &FoundMessage::id);

        if (found != pins_.end()) {
            *found = message;
            refresh();
        }
    });
}

void PinsPanel::open(const QString& origin, const QString& channel_id, QPointF corner)
{
    origin_ = origin;
    channel_id_ = channel_id;
    corner_ = corner;
    pending_ = 0;
    more_ = false;
    loaded_ = false;
    failure_.clear();
    last_cursor_.clear();
    pins_.clear();

    const GuildEntry* guild = store_.find(origin_);
    view_->clear_messages();
    view_->set_guild(guild ? guild->state : nullptr);

    request();
    shown_ = true;
    emit shown_changed();
}

void PinsPanel::set_shown(bool shown)
{
    if (shown == shown_) {
        return;
    }

    shown_ = shown;

    if (!shown) {
        pending_ = 0;
        closed_on_press_ = Popups::instance().presses();
    }

    emit shown_changed();
}

void PinsPanel::toggle(const QString& origin, const QString& channel_id, QPointF corner)
{
    if (shown_) {
        set_shown(false);
    } else if (closed_on_press_ != Popups::instance().presses()) {
        open(origin, channel_id, corner);
    }
}

MessageList* PinsPanel::list() const
{
    return view_->list();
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
    return panel_->status();
}

int PinsPanel::pin_count() const
{
    return static_cast<int>(pins_.size());
}

void PinsPanel::request()
{
    failure_.clear();
    pending_ = bridge_.list_pins(origin_, channel_id_, last_cursor_);

    if (pending_ == 0) {
        failure_ = qtTrId("pins.pinned_messages_could_not");
    }

    refresh();
}

void PinsPanel::add_pins(const QList<PinnedMessage>& pins, bool more)
{
    loaded_ = true;

    for (const PinnedMessage& pin : pins) {
        if (std::ranges::find(pins_, pin.message.id, &FoundMessage::id) == pins_.end()) {
            pins_.push_back(pin.message);
        }
    }

    more_ = more && !pins.isEmpty();

    if (!pins.isEmpty()) {
        last_cursor_ = pins.back().cursor;
    }

    refresh();
}

void PinsPanel::remove(const QString& message_id)
{
    pins_.removeIf([&](const FoundMessage& pin) { return pin.id == message_id; });
}

void PinsPanel::choose(const QString& message_id)
{
    auto found = std::ranges::find(pins_, message_id, &FoundMessage::id);

    if (found == pins_.end()) {
        return;
    }

    QString cursor = found->cursor;
    set_shown(false);
    emit message_chosen(origin_, channel_id_, message_id, cursor);
}

void PinsPanel::show_pin_menu(const QString& message_id, QPoint global)
{
    auto* menu = new ContextMenu { this };
    menu->add(qtTrId("pins.jump_message"), [this, message_id] { choose(message_id); }, { .icon = QStringLiteral("pin") });

    const GuildEntry* guild = store_.find(origin_);
    const core::Channel* channel = find_channel(guild, channel_id_);

    if (channel != nullptr && channel->permissions.manage_messages) {
        menu->add(qtTrId("pins.unpin_message"), [this, message_id] { bridge_.pin_message(origin_, channel_id_, message_id, false); },
            { .icon = QStringLiteral("pin-off") });
    }

    menu->popup(global);
}

void PinsPanel::refresh()
{
    QString status;

    if (!failure_.isEmpty()) {
        status = failure_;
    } else if (pending_ != 0 && pins_.isEmpty()) {
        status = qtTrId("pins.loading");
    } else if (loaded_ && pins_.isEmpty()) {
        status = qtTrId("pins.channel_has_no_pinned");
    }

    panel_->set_status(status);
    view_->set_found(pins_, more_);
}

} // namespace binguschat::ui
