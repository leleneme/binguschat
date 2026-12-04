// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "presence_store.hpp"

#include <QApplication>
#include <QColor>
#include <QEvent>
#include <QPainter>
#include <QRectF>

#include <algorithm>
#include <chrono>

namespace binguschat::ui {

namespace {

    using namespace std::chrono_literals;

    constexpr auto AWAY_AFTER = 10min;
    constexpr auto AWAY_CHECK = 30s;

    const QString STATUS_SETTING = QStringLiteral("presence.status");

    QString setting_value(core::PresenceStatus status)
    {
        switch (status) {
        case core::PresenceStatus::IDLE:
            return QStringLiteral("idle");
        case core::PresenceStatus::DO_NOT_DISTURB:
            return QStringLiteral("dnd");
        case core::PresenceStatus::INVISIBLE:
            return QStringLiteral("invisible");
        case core::PresenceStatus::ONLINE:
        case core::PresenceStatus::OFFLINE:
            break;
        }

        return QStringLiteral("online");
    }

    core::PresenceStatus from_setting(const QString& value)
    {
        if (value == QStringLiteral("idle")) {
            return core::PresenceStatus::IDLE;
        }

        if (value == QStringLiteral("dnd")) {
            return core::PresenceStatus::DO_NOT_DISTURB;
        }

        if (value == QStringLiteral("invisible")) {
            return core::PresenceStatus::INVISIBLE;
        }

        return core::PresenceStatus::ONLINE;
    }

} // namespace

PresenceStore::PresenceStore(Bridge& bridge, QObject* parent)
    : QObject { parent }
    , bridge_ { bridge }
{
    last_input_.start();

    connect(&bridge_, &Bridge::settings_restored, this, [this](const QHash<QString, QString>& settings) {
        chosen_ = from_setting(settings.value(STATUS_SETTING));
        restored_ = true;
        report();
    });

    connect(&bridge_, &Bridge::presences_changed, this, [this](const QString& origin, const QHash<QString, core::PresenceStatus>& presences, bool active) {
        if (!active) {
            presences_.remove(origin);
        } else {
            presences_.insert(origin, presences);
        }

        emit presences_changed(origin);
    });

    connect(&bridge_, &Bridge::signed_out, this, [this] {
        QStringList origins = presences_.keys();
        presences_.clear();

        for (const QString& origin : origins) {
            emit presences_changed(origin);
        }
    });

    away_check_.setInterval(AWAY_CHECK);
    connect(&away_check_, &QTimer::timeout, this, [this] {
        if (!away_ && last_input_.durationElapsed() >= AWAY_AFTER) {
            away_ = true;
            report();
        }
    });
    away_check_.start();

    qApp->installEventFilter(this);
}

core::PresenceStatus PresenceStore::chosen() const noexcept
{
    return chosen_;
}

void PresenceStore::choose(core::PresenceStatus status)
{
    if (status == core::PresenceStatus::OFFLINE || status == chosen_) {
        return;
    }

    chosen_ = status;
    bridge_.save_setting(STATUS_SETTING, setting_value(status));
    report();
}

core::PresenceStatus PresenceStore::reported() const noexcept
{
    return away_ && chosen_ == core::PresenceStatus::ONLINE ? core::PresenceStatus::IDLE : chosen_;
}

std::optional<core::PresenceStatus> PresenceStore::status(const QString& origin, const QString& member_id) const
{
    auto guild = presences_.constFind(origin);

    if (guild == presences_.constEnd()) {
        return std::nullopt;
    }

    return guild->value(member_id, core::PresenceStatus::OFFLINE);
}

bool PresenceStore::eventFilter(QObject* watched, QEvent* event)
{
    switch (event->type()) {
    case QEvent::KeyPress:
    case QEvent::MouseButtonPress:
    case QEvent::MouseMove:
    case QEvent::Wheel:
        last_input_.restart();

        if (away_) {
            away_ = false;
            report();
        }

        break;
    default:
        break;
    }

    return QObject::eventFilter(watched, event);
}

void PresenceStore::report()
{
    if (!restored_ || reported_ == reported()) {
        return;
    }

    reported_ = reported();
    bridge_.set_presence(*reported_);
    emit changed();
}

QString presence_name(core::PresenceStatus status)
{
    switch (status) {
    case core::PresenceStatus::ONLINE:
        return PresenceStore::tr("Online");
    case core::PresenceStatus::IDLE:
        return PresenceStore::tr("Idle");
    case core::PresenceStatus::DO_NOT_DISTURB:
        return PresenceStore::tr("Do Not Disturb");
    case core::PresenceStatus::INVISIBLE:
        return PresenceStore::tr("Invisible");
    case core::PresenceStatus::OFFLINE:
        break;
    }

    return PresenceStore::tr("Offline");
}

QColor presence_color(core::PresenceStatus status)
{
    switch (status) {
    case core::PresenceStatus::ONLINE:
        return QColor { 0x23, 0xa5, 0x5a };
    case core::PresenceStatus::IDLE:
        return QColor { 0xf0, 0xb2, 0x32 };
    case core::PresenceStatus::DO_NOT_DISTURB:
        return QColor { 0xf2, 0x3f, 0x43 };
    case core::PresenceStatus::INVISIBLE:
    case core::PresenceStatus::OFFLINE:
        break;
    }

    return QColor { 0x80, 0x84, 0x8e };
}

void paint_presence(QPainter& painter, const QRectF& avatar, core::PresenceStatus status, const QColor& background)
{
    qreal side = std::max<qreal>(8, avatar.width() * 0.4);
    qreal ring = std::max<qreal>(1.5, side * 0.18);
    QRectF dot { avatar.right() - side, avatar.bottom() - side, side, side };

    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::NoPen);

    painter.setBrush(background);
    painter.drawEllipse(dot.adjusted(-ring, -ring, ring, ring));

    painter.setBrush(presence_color(status));
    painter.drawEllipse(dot);

    // Offline and invisible are hollow, as in other chat apps.
    if (status == core::PresenceStatus::OFFLINE || status == core::PresenceStatus::INVISIBLE) {
        qreal hole = side * 0.25;
        painter.setBrush(background);
        painter.drawEllipse(dot.adjusted(hole, hole, -hole, -hole));
    }

    painter.restore();
}

} // namespace binguschat::ui
