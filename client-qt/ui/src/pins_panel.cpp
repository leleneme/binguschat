// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "pins_panel.hpp"

#include "message_list.hpp"
#include "quick.hpp"

#include "found_panel.hpp"
#include "guild_store.hpp"
#include "icons.hpp"
#include "message_view.hpp"

#include <QGuiApplication>
#include <QMenu>
#include <QScreen>
#include <QQmlError>
#include <QQuickWidget>
#include <QVBoxLayout>

#include <algorithm>

namespace binguschat::ui {

namespace {

    constexpr int WIDTH = 440;
    constexpr int MAX_HEIGHT = 560;
    constexpr int ICON = 16;

} // namespace

PinsPanel::PinsPanel(Bridge& bridge, GuildStore& store, AvatarStore& avatars, QWidget* parent)
    : QWidget { parent, Qt::Popup }
    , bridge_ { bridge }
    , store_ { store }
    , panel_ { new FoundPanel { tr("Pinned Messages"), QStringLiteral("pin"), true, this } }
    , view_ { new MessageView { [this](QPointF point) { return quick_->mapToGlobal(point.toPoint()); }, true, this } }
    , quick_ { new QQuickWidget { &quick_engine(), this } }
{
    setObjectName("pins_panel");
    setAttribute(Qt::WA_TranslucentBackground);

    quick_->setResizeMode(QQuickWidget::SizeRootObjectToView);
    quick_->setClearColor(Qt::transparent);
    quick_->setFocusPolicy(Qt::StrongFocus);
    quick_->setInitialProperties({ { QStringLiteral("list"), QVariant::fromValue(view_->list()) }, { QStringLiteral("panel"), QVariant::fromValue(panel_) } });
    quick_->loadFromModule(QStringLiteral("Binguschat"), QStringLiteral("FoundView"));

    for (const QQmlError& error : quick_->errors()) {
        qWarning("%s", qPrintable(error.toString()));
    }

    setFocusProxy(quick_);
    view_->set_avatars(&avatars);

    auto* layout = new QVBoxLayout { this };
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(quick_);

    connect(panel_, &FoundPanel::close_requested, this, &QWidget::hide);
    connect(view_, &MessageView::message_chosen, this, &PinsPanel::choose);
    connect(view_, &MessageView::menu_requested, this, [this](const QString& key, const QString&, QPoint global) {
        if (key.startsWith(QStringLiteral("m:"))) {
            show_pin_menu(key.mid(2), global);
        }
    });

    connect(view_, &MessageView::newer_requested, this, [this] {
        if (isVisible() && more_ && pending_ == 0 && failure_.isEmpty()) {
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

void PinsPanel::open(const QString& origin, const QString& channel_id, QPoint corner)
{
    origin_ = origin;
    channel_id_ = channel_id;
    pending_ = 0;
    more_ = false;
    loaded_ = false;
    failure_.clear();
    last_cursor_.clear();
    pins_.clear();

    const GuildEntry* guild = store_.find(origin_);
    view_->clear_messages();
    view_->set_guild(guild ? guild->state : nullptr);

    QScreen* screen = QGuiApplication::screenAt(corner);
    QRect available = screen != nullptr ? screen->availableGeometry() : QRect { };
    corner.ry() += 4;
    int height = MAX_HEIGHT;

    if (QWidget* window = parentWidget() != nullptr ? parentWidget()->window() : nullptr) {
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
    quick_->setFocus();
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

void PinsPanel::hideEvent(QHideEvent* event)
{
    pending_ = 0;
    QWidget::hideEvent(event);
}

void PinsPanel::request()
{
    failure_.clear();
    pending_ = bridge_.list_pins(origin_, channel_id_, last_cursor_);

    if (pending_ == 0) {
        failure_ = tr("The pinned messages could not be loaded.");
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
    hide();
    emit message_chosen(origin_, channel_id_, message_id, cursor);
}

void PinsPanel::show_pin_menu(const QString& message_id, QPoint global)
{
    QMenu menu { this };
    QColor muted = palette().color(QPalette::PlaceholderText);

    menu.addAction(feather_icon(QStringLiteral("pin"), ICON, muted, devicePixelRatioF()), tr("&Jump to Message"), this,
        [this, message_id] { choose(message_id); });

    const GuildEntry* guild = store_.find(origin_);
    const core::Channel* channel = find_channel(guild, channel_id_);

    if (channel != nullptr && channel->permissions.manage_messages) {
        menu.addAction(feather_icon(QStringLiteral("pin-off"), ICON, muted, devicePixelRatioF()), tr("&Unpin Message"), this,
            [this, message_id] { bridge_.pin_message(origin_, channel_id_, message_id, false); });
    }

    menu.exec(global);
}

void PinsPanel::refresh()
{
    QString status;

    if (!failure_.isEmpty()) {
        status = failure_;
    } else if (pending_ != 0 && pins_.isEmpty()) {
        status = tr("Loading…");
    } else if (loaded_ && pins_.isEmpty()) {
        status = tr("This channel has no pinned messages yet.");
    }

    panel_->set_status(status);
    view_->set_found(pins_, more_);
}

// The view's items let go of the panel before it goes.
PinsPanel::~PinsPanel()
{
    delete quick_;
    delete view_;
}

} // namespace binguschat::ui
