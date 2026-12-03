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

#include <functional>
#include <memory>

namespace binguschat::ui {

class AvatarStore;
class GuildStore;

// One desktop notification.
struct DesktopNotification {
    QString summary;
    QString body;

    // A picture beside it (the author's avatar), or empty.
    QString image;

    bool mention = false;
};

// Shows notifications on the desktop. One per key (a channel): showing another with the same key
// replaces it, so a busy channel is one notification, not a stack.
class Notifier : public QObject {
    Q_OBJECT

public:
    using QObject::QObject;

    [[nodiscard]] virtual bool available() const = 0;
    virtual void show(const QString& key, const DesktopNotification& notification) = 0;
    virtual void close(const QString& key) = 0;

signals:
    // The user clicked the notification.
    void activated(const QString& key);
};

// The desktop's own notifications: org.freedesktop.Notifications over D-Bus where there is one
// (Linux and the BSDs); elsewhere, none yet.
[[nodiscard]] std::unique_ptr<Notifier> make_desktop_notifier(QObject* parent = nullptr);

// How much of a guild or channel to be told about. DEFAULT defers: a channel to its guild, a guild to
// the app's setting.
enum class NotifyLevel {
    DEFAULT,
    ALL,
    MENTIONS,
    NOTHING,
};

// Decides which new messages become notifications, and keeps the settings that decide it:
// notifications on or off, the level for every guild, and levels for single guilds and channels.
// Never for the user's own messages, or for the channel the user is looking at.
class NotificationCenter : public QObject {
    Q_OBJECT

public:
    NotificationCenter(Bridge& bridge, GuildStore& guilds, AvatarStore& avatars, Notifier& notifier, QObject* parent = nullptr);

    // The saved settings, at startup.
    void apply_settings(const QHash<QString, QString>& settings);

    // Whether the user is looking at that channel now (the window is active and shows it).
    void set_visible_check(std::function<bool(const QString& origin, const QString& channel_id)> visible);

    [[nodiscard]] Notifier& notifier() const noexcept;

    [[nodiscard]] bool enabled() const noexcept;
    void set_enabled(bool enabled);

    // While on, nothing pops up; counts and badges still change. Not saved: it follows the status.
    void set_do_not_disturb(bool on);

    // For every guild that does not say otherwise: ALL, MENTIONS or NOTHING.
    [[nodiscard]] NotifyLevel default_level() const noexcept;
    void set_default_level(NotifyLevel level);

    // As set (DEFAULT when not), and as it applies.
    [[nodiscard]] NotifyLevel guild_level(const QString& origin) const;
    void set_guild_level(const QString& origin, NotifyLevel level);
    [[nodiscard]] NotifyLevel channel_level(const QString& origin, const QString& channel_id) const;
    void set_channel_level(const QString& origin, const QString& channel_id, NotifyLevel level);
    [[nodiscard]] NotifyLevel effective_level(const QString& origin, const QString& channel_id) const;

    // The user is looking at the channel: its notification goes away.
    void channel_read(const QString& origin, const QString& channel_id);

    // A sample, from the settings, to see what they look like.
    void show_test();

signals:
    // A notification was clicked: show that channel.
    void open_channel(const QString& origin, const QString& channel_id);

    // A notification was shown, for the window to ask for attention.
    void notified();

private:
    void message_received(const QString& origin, const IncomingMessage& message);
    void messages_counted(const QString& origin, const ChannelCounts& channels);
    void show(const QString& origin, const QString& channel_id, DesktopNotification notification, int count = 1);
    void save(const QString& key, NotifyLevel level);

    Bridge& bridge_;
    GuildStore& guilds_;
    AvatarStore& avatars_;
    Notifier& notifier_;
    std::function<bool(const QString&, const QString&)> visible_;

    bool enabled_ = true;
    bool do_not_disturb_ = false;
    NotifyLevel default_ = NotifyLevel::MENTIONS;
    QHash<QString, NotifyLevel> levels_;

    // Messages in each channel's notification since it was last read.
    QHash<QString, int> waiting_;
};

} // namespace binguschat::ui
