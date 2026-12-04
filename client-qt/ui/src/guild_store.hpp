// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include "bridge.hpp"

#include <QHash>
#include <QObject>
#include <QString>
#include <QStringList>

namespace binguschat::ui {

// What the UI knows about one guild.
struct GuildEntry {
    enum class Status {
        // Nothing loaded yet.
        LOADING,
        // Showing the copy saved on this device while the guild's own loads.
        CACHED,
        READY,
        // The last load failed; `failure` says why. A cached state may still be shown.
        FAILED,
    };

    QString origin;
    GuildStatePtr state;
    Status status = Status::LOADING;
    QString failure;
    core::GuildConnection connection = core::GuildConnection::PENDING;

    // New messages per channel ID since the user last looked, and mentions of the user.
    QHash<QString, quint64> unread;
    int mentions = 0;

    // The guild's name, or its address until the state loads.
    [[nodiscard]] QString name() const;

    [[nodiscard]] bool has_unread() const;
};

// The state's channel with this ID, or null.
[[nodiscard]] const core::Channel* find_channel(const core::GuildState* state, const QString& channel_id);

[[nodiscard]] const core::Channel* find_channel(const GuildEntry* guild, const QString& channel_id);

// Every guild the user has a session with, in the order they were added, kept from the bridge's
// signals. Views read it and listen for changes.
class GuildStore : public QObject {
    Q_OBJECT

public:
    explicit GuildStore(Bridge& bridge, QObject* parent = nullptr);

    [[nodiscard]] const QStringList& origins() const noexcept;

    // Null if there is no such guild.
    [[nodiscard]] const GuildEntry* find(const QString& origin) const;

    // The channel the user is looking at: its new messages are read at once.
    void set_current(const QString& origin, const QString& channel_id);

    void mark_read(const QString& origin, const QString& channel_id);

signals:
    void guild_added(const QString& origin);
    void guild_changed(const QString& origin);
    void unread_changed(const QString& origin);
    void connection_changed(const QString& origin);
    void guild_removed(const QString& origin, const QString& reason);

private:
    void add(const QString& origin);
    GuildEntry* entry(const QString& origin);

    QStringList origins_;
    QHash<QString, GuildEntry> guilds_;
    QString current_origin_;
    QString current_channel_;
};

} // namespace binguschat::ui
