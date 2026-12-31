// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "guild_store.hpp"

#include <QUrl>

#include <algorithm>

namespace binguschat::ui {

QString GuildEntry::name() const
{
    if (state && !state->name.empty()) {
        return QString::fromStdString(state->name);
    }

    QUrl url { origin };
    return url.host().isEmpty() ? origin : url.host();
}

QString GuildEntry::icon_hash() const
{
    return state && state->icon_hash ? QString::fromStdString(*state->icon_hash) : QString { };
}

bool GuildEntry::has_unread() const
{
    for (quint64 count : unread) {
        if (count > 0) {
            return true;
        }
    }

    return false;
}

const core::Channel* find_channel(const core::GuildState* state, const QString& channel_id)
{
    if (state == nullptr || channel_id.isEmpty()) {
        return nullptr;
    }

    auto found = std::ranges::find(state->channels, channel_id.toStdString(), &core::Channel::id);
    return found == state->channels.end() ? nullptr : &*found;
}

const core::Channel* find_channel(const GuildEntry* guild, const QString& channel_id)
{
    return find_channel(guild != nullptr ? guild->state.get() : nullptr, channel_id);
}

GuildStore::GuildStore(Bridge& bridge, QObject* parent)
    : QObject { parent }
{
    connect(&bridge, &Bridge::guild_added, this, &GuildStore::add);

    connect(&bridge, &Bridge::guild_state_changed, this, [this](const QString& origin, const GuildStatePtr& state) {
        add(origin);
        GuildEntry* guild = entry(origin);

        // A failed load keeps its message while the cached copy is all there is.
        guild->state = state;
        guild->status = !state->cached ? GuildEntry::Status::READY
            : guild->status == GuildEntry::Status::FAILED ? GuildEntry::Status::FAILED
                                                          : GuildEntry::Status::CACHED;

        if (!state->cached) {
            guild->failure.clear();
            guild->outdated = false;
        }

        emit guild_changed(origin);
    });

    connect(&bridge, &Bridge::guild_load_failed, this, [this](const QString& origin, const QString& message, bool outdated) {
        if (GuildEntry* guild = entry(origin)) {
            // A state already loaded this run stays good; only say the refresh failed.
            guild->failure = message;
            guild->outdated = outdated;

            if (guild->status != GuildEntry::Status::READY) {
                guild->status = GuildEntry::Status::FAILED;
            }

            emit guild_changed(origin);
        }
    });

    // Signing out on purpose leaves every guild on this device; the reason goes unsaid.
    connect(&bridge, &Bridge::signed_out, this, [this](const QString&, bool requested) {
        if (!requested) {
            return;
        }

        for (const QString& origin : QStringList { origins_ }) {
            guilds_.remove(origin);
            origins_.removeAll(origin);
            emit guild_removed(origin, { });
        }
    });

    connect(&bridge, &Bridge::guild_connection_changed, this, [this](const QString& origin, core::GuildConnection connection) {
        if (GuildEntry* guild = entry(origin); guild != nullptr && guild->connection != connection) {
            guild->connection = connection;
            emit connection_changed(origin);
        }
    });

    connect(&bridge, &Bridge::guild_session_lost, this, [this](const QString& origin, const QString& message) {
        if (guilds_.remove(origin) > 0) {
            origins_.removeAll(origin);
            emit guild_removed(origin, message);
        }
    });

    connect(&bridge, &Bridge::guild_left, this, [this](quint64, const QString& origin) {
        if (guilds_.remove(origin) > 0) {
            origins_.removeAll(origin);
            emit guild_removed(origin, { });
        }
    });

    connect(&bridge, &Bridge::guild_activity, this, [this](const QString& origin, const ChannelCounts& channels, int mentions) {
        GuildEntry* guild = entry(origin);

        if (guild == nullptr) {
            return;
        }

        for (const auto& [channel, count] : channels) {
            if (origin == current_origin_ && channel == current_channel_) {
                continue;
            }

            guild->unread[channel] += count;
        }

        guild->mentions += mentions;
        emit unread_changed(origin);
    });

    connect(&bridge, &Bridge::live_message_created, this,
        [this](const QString& origin, const QString& channel_id, const QString& author, const QStringList& mentions, bool system) {
            GuildEntry* guild = entry(origin);

            if (guild == nullptr || (origin == current_origin_ && channel_id == current_channel_)) {
                return;
            }

            QString self = guild->state ? QString::fromStdString(guild->state->self.id) : QString { };
            bool mentioned = !self.isEmpty() && author != self && mentions.contains(self);

            // System entries count only when they concern the user.
            if (system && !mentioned) {
                return;
            }

            guild->unread[channel_id] += 1;

            if (mentioned) {
                guild->mentions += 1;
            }

            emit unread_changed(origin);
        });
}

const QStringList& GuildStore::origins() const noexcept
{
    return origins_;
}

const GuildEntry* GuildStore::find(const QString& origin) const
{
    auto found = guilds_.constFind(origin);
    return found == guilds_.constEnd() ? nullptr : &found.value();
}

void GuildStore::set_current(const QString& origin, const QString& channel_id)
{
    current_origin_ = origin;
    current_channel_ = channel_id;

    if (!channel_id.isEmpty()) {
        mark_read(origin, channel_id);
    }
}

void GuildStore::mark_read(const QString& origin, const QString& channel_id)
{
    GuildEntry* guild = entry(origin);

    if (guild == nullptr || guild->unread.value(channel_id) == 0) {
        return;
    }

    guild->unread.remove(channel_id);

    // Mentions are not counted per channel, so reading the last unread channel clears them.
    if (!guild->has_unread()) {
        guild->mentions = 0;
    }

    emit unread_changed(origin);
}

void GuildStore::add(const QString& origin)
{
    if (guilds_.contains(origin)) {
        return;
    }

    guilds_.insert(origin, GuildEntry { .origin = origin, .state = nullptr, .status = GuildEntry::Status::LOADING, .failure = { }, .unread = { }, .mentions = 0 });
    origins_.push_back(origin);
    emit guild_added(origin);
}

GuildEntry* GuildStore::entry(const QString& origin)
{
    auto found = guilds_.find(origin);
    return found == guilds_.end() ? nullptr : &found.value();
}

} // namespace binguschat::ui
