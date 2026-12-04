// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "notifications.hpp"

#include "avatar.hpp"
#include "guild_store.hpp"
#include "message_model.hpp"

#include <QSet>
#include <QUrl>

#if defined(BINGUSCHAT_DBUS_NOTIFICATIONS)
#include <QDBusConnection>
#include <QDBusInterface>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#endif

#include <algorithm>
#include <optional>

namespace binguschat::ui {

namespace {

    const QString ENABLED_SETTING = QStringLiteral("notify.enabled");
    const QString LEVEL_SETTING = QStringLiteral("notify.level");

    // Per guild and per channel: "notify.guild:<origin>" and "notify.channel:<origin> <channel ID>".
    QString guild_key(const QString& origin)
    {
        return QStringLiteral("notify.guild:") + origin;
    }

    QString channel_key(const QString& origin, const QString& channel_id)
    {
        return QStringLiteral("notify.channel:%1 %2").arg(origin, channel_id);
    }

    // One notification per channel.
    QString notification_key(const QString& origin, const QString& channel_id)
    {
        return origin + u'\n' + channel_id;
    }

    QString level_name(NotifyLevel level)
    {
        switch (level) {
        case NotifyLevel::ALL:
            return QStringLiteral("all");
        case NotifyLevel::MENTIONS:
            return QStringLiteral("mentions");
        case NotifyLevel::NOTHING:
            return QStringLiteral("nothing");
        case NotifyLevel::DEFAULT:
            break;
        }

        return { };
    }

    NotifyLevel level_from(const QString& name)
    {
        if (name == QStringLiteral("all")) {
            return NotifyLevel::ALL;
        }

        if (name == QStringLiteral("mentions")) {
            return NotifyLevel::MENTIONS;
        }

        if (name == QStringLiteral("nothing")) {
            return NotifyLevel::NOTHING;
        }

        return NotifyLevel::DEFAULT;
    }

    // Where nothing shows notifications: the window still asks for attention.
    class NoNotifier : public Notifier {
    public:
        using Notifier::Notifier;

        [[nodiscard]] bool available() const override
        {
            return false;
        }

        void show(const QString&, const DesktopNotification&) override { }
        void close(const QString&) override { }
    };

#if defined(BINGUSCHAT_DBUS_NOTIFICATIONS)

    // The Desktop Notifications Specification, version 1.2: Notify, CloseNotification, and the
    // ActionInvoked and NotificationClosed signals.
    class DBusNotifier : public Notifier {
        Q_OBJECT

    public:
        explicit DBusNotifier(QObject* parent)
            : Notifier { parent }
            , bus_ { QDBusConnection::sessionBus() }
        {
            bus_.connect(SERVICE, PATH, INTERFACE, QStringLiteral("ActionInvoked"), this, SLOT(action_invoked(uint, QString)));
            bus_.connect(SERVICE, PATH, INTERFACE, QStringLiteral("NotificationClosed"), this, SLOT(closed(uint, uint)));
        }

        [[nodiscard]] bool available() const override
        {
            return bus_.isConnected();
        }

        void show(const QString& key, const DesktopNotification& notification) override
        {
            // Until the server gives the first one an ID, another would open a second popup: it
            // replaces the first once the ID is known.
            if (pending_.contains(key)) {
                waiting_.insert(key, notification);
                closing_.remove(key);
                return;
            }

            QVariantMap hints;
            hints.insert(QStringLiteral("category"), QStringLiteral("im.received"));
            hints.insert(QStringLiteral("desktop-entry"), QStringLiteral("binguschat"));
            hints.insert(QStringLiteral("urgency"), QVariant::fromValue<uchar>(1));

            if (!notification.image.isEmpty()) {
                hints.insert(QStringLiteral("image-path"), QUrl::fromLocalFile(notification.image).toString());
            }

            // Servers may read the body as simple markup; it is the user's text, not ours.
            QDBusMessage call = QDBusMessage::createMethodCall(SERVICE, PATH, INTERFACE, QStringLiteral("Notify"));
            call << QStringLiteral("Binguschat") << ids_.value(key, 0U) << QString { } << notification.summary
                 << notification.body.toHtmlEscaped() << QStringList { QStringLiteral("default"), tr("Open") } << hints << -1;

            auto* watcher = new QDBusPendingCallWatcher { bus_.asyncCall(call), this };

            pending_.insert(key);
            closing_.remove(key);

            connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, key](QDBusPendingCallWatcher* finished) {
                QDBusPendingReply<uint> reply = *finished;
                finished->deleteLater();
                pending_.remove(key);

                std::optional<DesktopNotification> next;

                if (auto found = waiting_.find(key); found != waiting_.end()) {
                    next = std::move(found.value());
                    waiting_.erase(found);
                }

                if (reply.isError()) {
                    if (next) {
                        show(key, *next);
                    }

                    return;
                }

                // Read before the server answered: close it now that it has an ID.
                if (closing_.remove(key)) {
                    close_id(reply.value());
                    return;
                }

                ids_.insert(key, reply.value());
                keys_.insert(reply.value(), key);

                if (next) {
                    show(key, *next);
                }
            });
        }

        void close(const QString& key) override
        {
            waiting_.remove(key);

            if (pending_.contains(key)) {
                closing_.insert(key);
            }

            auto id = ids_.take(key);

            if (id == 0) {
                return;
            }

            keys_.remove(id);
            close_id(id);
        }

    private slots:
        void action_invoked(uint id, const QString& action)
        {
            if (auto key = keys_.value(id); !key.isEmpty() && action == QStringLiteral("default")) {
                emit activated(key);
            }
        }

        void closed(uint id, uint)
        {
            if (auto key = keys_.take(id); !key.isEmpty()) {
                ids_.remove(key);
            }
        }

    private:
        void close_id(uint id)
        {
            bus_.asyncCall(QDBusMessage::createMethodCall(SERVICE, PATH, INTERFACE, QStringLiteral("CloseNotification")) << id);
        }

        static inline const QString SERVICE = QStringLiteral("org.freedesktop.Notifications");
        static inline const QString PATH = QStringLiteral("/org/freedesktop/Notifications");
        static inline const QString INTERFACE = QStringLiteral("org.freedesktop.Notifications");

        QDBusConnection bus_;
        QHash<QString, uint> ids_;
        QHash<QString, DesktopNotification> waiting_;
        QHash<uint, QString> keys_;
        QSet<QString> pending_;
        QSet<QString> closing_;
    };

#endif

} // namespace

std::unique_ptr<Notifier> make_desktop_notifier(QObject* parent)
{
#if defined(BINGUSCHAT_DBUS_NOTIFICATIONS)
    return std::make_unique<DBusNotifier>(parent);
#else
    return std::make_unique<NoNotifier>(parent);
#endif
}

NotificationCenter::NotificationCenter(Bridge& bridge, GuildStore& guilds, AvatarStore& avatars, Notifier& notifier, QObject* parent)
    : QObject { parent }
    , bridge_ { bridge }
    , guilds_ { guilds }
    , avatars_ { avatars }
    , notifier_ { notifier }
{
    connect(&bridge_, &Bridge::message_received, this, &NotificationCenter::message_received);
    connect(&bridge_, &Bridge::messages_counted, this, &NotificationCenter::messages_counted);

    connect(&notifier_, &Notifier::activated, this, [this](const QString& key) {
        qsizetype split = key.indexOf(u'\n');

        if (split > 0) {
            emit open_channel(key.left(split), key.mid(split + 1));
        }
    });

    // A guild that is gone has nothing to open.
    connect(&guilds_, &GuildStore::guild_removed, this, [this](const QString& origin) {
        for (const QString& key : waiting_.keys()) {
            if (key.startsWith(origin + u'\n')) {
                waiting_.remove(key);
                notifier_.close(key);
            }
        }
    });

    // Signing out on purpose: nothing of that account's should stay on screen.
    connect(&bridge_, &Bridge::signed_out, this, [this](const QString&, bool requested) {
        if (!requested) {
            return;
        }

        for (const QString& key : waiting_.keys()) {
            notifier_.close(key);
        }

        waiting_.clear();
    });
}

void NotificationCenter::apply_settings(const QHash<QString, QString>& settings)
{
    enabled_ = settings.value(ENABLED_SETTING) != QStringLiteral("off");

    NotifyLevel level = level_from(settings.value(LEVEL_SETTING));
    default_ = level == NotifyLevel::DEFAULT ? NotifyLevel::MENTIONS : level;

    levels_.clear();

    for (auto it = settings.begin(); it != settings.end(); ++it) {
        if (it.key().startsWith(QStringLiteral("notify.guild:")) || it.key().startsWith(QStringLiteral("notify.channel:"))) {
            if (NotifyLevel saved = level_from(it.value()); saved != NotifyLevel::DEFAULT) {
                levels_.insert(it.key(), saved);
            }
        }
    }
}

void NotificationCenter::set_visible_check(std::function<bool(const QString&, const QString&)> visible)
{
    visible_ = std::move(visible);
}

Notifier& NotificationCenter::notifier() const noexcept
{
    return notifier_;
}

bool NotificationCenter::enabled() const noexcept
{
    return enabled_;
}

void NotificationCenter::set_enabled(bool enabled)
{
    enabled_ = enabled;
    bridge_.save_setting(ENABLED_SETTING, enabled ? QStringLiteral("on") : QStringLiteral("off"));
}

NotifyLevel NotificationCenter::default_level() const noexcept
{
    return default_;
}

void NotificationCenter::set_default_level(NotifyLevel level)
{
    default_ = level == NotifyLevel::DEFAULT ? NotifyLevel::MENTIONS : level;
    bridge_.save_setting(LEVEL_SETTING, level_name(default_));
}

NotifyLevel NotificationCenter::guild_level(const QString& origin) const
{
    return levels_.value(guild_key(origin), NotifyLevel::DEFAULT);
}

void NotificationCenter::set_guild_level(const QString& origin, NotifyLevel level)
{
    save(guild_key(origin), level);
}

NotifyLevel NotificationCenter::channel_level(const QString& origin, const QString& channel_id) const
{
    return levels_.value(channel_key(origin, channel_id), NotifyLevel::DEFAULT);
}

void NotificationCenter::set_channel_level(const QString& origin, const QString& channel_id, NotifyLevel level)
{
    save(channel_key(origin, channel_id), level);
}

NotifyLevel NotificationCenter::effective_level(const QString& origin, const QString& channel_id) const
{
    if (NotifyLevel channel = channel_level(origin, channel_id); channel != NotifyLevel::DEFAULT) {
        return channel;
    }

    if (NotifyLevel guild = guild_level(origin); guild != NotifyLevel::DEFAULT) {
        return guild;
    }

    return default_;
}

void NotificationCenter::channel_read(const QString& origin, const QString& channel_id)
{
    QString key = notification_key(origin, channel_id);

    if (waiting_.remove(key) > 0) {
        notifier_.close(key);
    }
}

void NotificationCenter::show_test()
{
    notifier_.show(QStringLiteral("test"), { .summary = tr("Binguschat"), .body = tr("This is how notifications look."), .image = { }, .mention = false });
}

void NotificationCenter::save(const QString& key, NotifyLevel level)
{
    if (level == NotifyLevel::DEFAULT) {
        levels_.remove(key);
    } else {
        levels_.insert(key, level);
    }

    // An empty value is the same as none: the default.
    bridge_.save_setting(key, level_name(level));
}

void NotificationCenter::message_received(const QString& origin, const IncomingMessage& message)
{
    const GuildEntry* guild = guilds_.find(origin);

    if (!enabled_ || guild == nullptr || !guild->state) {
        return;
    }

    const core::GuildState& state = *guild->state;
    QString self = QString::fromStdString(state.self.id);

    // The user's own, sent from here or elsewhere.
    if (message.author_member_id == self) {
        return;
    }

    bool mention = message.mentions.contains(self);
    NotifyLevel level = effective_level(origin, message.channel_id);

    // System entries notify only the member they concern, whatever the level (short of nothing).
    bool system = !message.system_kind.isEmpty();
    bool pin = message.system_kind == QString::fromUtf8(core::MESSAGE_KIND_PIN);

    if (level == NotifyLevel::NOTHING || (level == NotifyLevel::MENTIONS && !mention) || (system && !(pin && mention))) {
        return;
    }

    auto member = std::ranges::find(state.members, message.author_member_id.toStdString(), &core::Member::id);
    QString author = member != state.members.end() ? member_name(*member) : tr("Someone");

    QString image;

    if (member != state.members.end() && member->avatar) {
        image = avatars_.file(QString::fromStdString(member->issuer), QString::fromStdString(*member->avatar));
    }

    // A pin entry's content is how the pinned message starts.
    if (pin) {
        QString excerpt = readable_text(&state, message.content).simplified();
        show(origin, message.channel_id,
            { .summary = tr("%1 pinned your message").arg(author), .body = excerpt.isEmpty() ? tr("A message of yours was pinned.") : excerpt,
                .image = image, .mention = true });
        return;
    }

    QString body = readable_text(&state, message.content);

    if (body.isEmpty() && !message.attachments.isEmpty()) {
        body = message.attachments.size() == 1 ? tr("Sent a file: %1").arg(message.attachments.front())
                                               : tr("Sent %1 files: %2").arg(message.attachments.size()).arg(message.attachments.join(QStringLiteral(", ")));
    }

    show(origin, message.channel_id,
        { .summary = mention ? tr("%1 mentioned you").arg(author) : author, .body = body, .image = image, .mention = mention });
}

void NotificationCenter::messages_counted(const QString& origin, const ChannelCounts& channels)
{
    // Background polling only counts messages that do not mention the user: worth a notification
    // only where the user wants every message.
    if (!enabled_ || guilds_.find(origin) == nullptr) {
        return;
    }

    for (const auto& [channel_id, count] : channels) {
        if (count == 0 || effective_level(origin, channel_id) != NotifyLevel::ALL) {
            continue;
        }

        show(origin, channel_id,
            { .summary = tr("New messages"), .body = count == 1 ? tr("1 new message") : tr("%1 new messages").arg(count), .image = { }, .mention = false },
            static_cast<int>(count));
    }
}

void NotificationCenter::set_do_not_disturb(bool on)
{
    do_not_disturb_ = on;
}

void NotificationCenter::show(const QString& origin, const QString& channel_id, DesktopNotification notification, int count)
{
    if (do_not_disturb_ || (visible_ && visible_(origin, channel_id))) {
        return;
    }

    const GuildEntry* guild = guilds_.find(origin);
    QString channel_name;

    if (guild != nullptr && guild->state) {
        auto channel = std::ranges::find(guild->state->channels, channel_id.toStdString(), &core::Channel::id);

        if (channel != guild->state->channels.end()) {
            channel_name = QString::fromStdString(channel->name);
        }
    }

    // Where it was, after who: "Henrique (#general, Rômulo's Place)", and how many are waiting there.
    QString key = notification_key(origin, channel_id);
    int earlier = waiting_.value(key);
    waiting_[key] = earlier + count;
    QString place = channel_name.isEmpty() ? (guild ? guild->name() : origin) : tr("#%1, %2").arg(channel_name, guild ? guild->name() : origin);

    notification.summary = tr("%1 (%2)").arg(notification.summary, place);

    if (earlier > 0) {
        notification.body += u'\n' + tr("and %1 more").arg(earlier);
    }

    notifier_.show(key, notification);
    emit notified();
}

} // namespace binguschat::ui

#if defined(BINGUSCHAT_DBUS_NOTIFICATIONS)
#include "notifications.moc"
#endif
