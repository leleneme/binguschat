// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include "bridge.hpp"

#include <QElapsedTimer>
#include <QHash>
#include <QObject>
#include <QString>
#include <QTimer>

#include <optional>

class QColor;
class QPainter;
class QRectF;

namespace binguschat::ui {

// The user's own status and who is online in the active guilds (client spec §8, presence). The
// chosen status is saved; while it is online, no input to the app for a while shows the user idle
// until the next one.
class PresenceStore : public QObject {
    Q_OBJECT

public:
    explicit PresenceStore(Bridge& bridge, QObject* parent = nullptr);

    // What the user picked: online, idle, do not disturb or invisible.
    [[nodiscard]] core::PresenceStatus chosen() const noexcept;
    void choose(core::PresenceStatus status);

    // What the guilds are told: the choice, or idle while the user is away.
    [[nodiscard]] core::PresenceStatus reported() const noexcept;

    // A member's status in a guild; unset when the guild reports none (not active, or a guild
    // without presence).
    [[nodiscard]] std::optional<core::PresenceStatus> status(const QString& origin, const QString& member_id) const;

signals:
    void changed();
    void presences_changed(const QString& origin);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void report();

    Bridge& bridge_;
    core::PresenceStatus chosen_ = core::PresenceStatus::ONLINE;
    std::optional<core::PresenceStatus> reported_;
    bool restored_ = false;
    bool away_ = false;
    QElapsedTimer last_input_;
    QTimer away_check_;
    QHash<QString, QHash<QString, core::PresenceStatus>> presences_;
};

[[nodiscard]] QString presence_name(core::PresenceStatus status);
[[nodiscard]] QColor presence_color(core::PresenceStatus status);

// The status dot at the bottom right of an avatar drawn in `avatar`, cut out of it with a ring of
// `background`.
void paint_presence(QPainter& painter, const QRectF& avatar, core::PresenceStatus status, const QColor& background);

} // namespace binguschat::ui
