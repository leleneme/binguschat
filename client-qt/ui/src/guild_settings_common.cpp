// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "guild_settings_common.hpp"

#include "bridge.hpp"
#include "message_model.hpp"

#include <QColor>

#include <algorithm>

namespace binguschat::ui {

GuildActions::GuildActions(Bridge& bridge, QString origin, QObject* parent)
    : QObject { parent }
    , bridge_ { bridge }
    , origin_ { std::move(origin) }
{
    connect(&bridge_, &Bridge::guild_action_done, this, [this](quint64 request, const QString&, const core::GuildActionResult& result) {
        auto found = pending_.find(request);

        if (found == pending_.end()) {
            return;
        }

        Done done = std::move(found->first);
        pending_.erase(found);
        done(result);
    });

    connect(&bridge_, &Bridge::guild_action_failed, this, [this](quint64 request, const QString&, const QString& message) {
        auto found = pending_.find(request);

        if (found == pending_.end()) {
            return;
        }

        Failed failed = std::move(found->second);
        pending_.erase(found);
        failed(message);
    });
}

const QString& GuildActions::origin() const noexcept
{
    return origin_;
}

void GuildActions::run(core::GuildAction action, Done done, Failed failed)
{
    quint64 request = bridge_.manage_guild(origin_, std::move(action));

    if (request == 0) {
        failed(tr("The client is busy. Try again."));
        return;
    }

    pending_.insert(request, { std::move(done), std::move(failed) });
}

GuildSection::GuildSection(GuildActions& actions, QObject* parent)
    : QObject { parent }
    , actions_ { actions }
{
}

void GuildSection::set_state(const GuildStatePtr& state)
{
    state_ = state;
}

void GuildSection::set_status(const QString& text, bool failed)
{
    if (text != status_ || failed != failed_) {
        status_ = text;
        failed_ = failed;
        emit status_changed();
    }
}

void GuildSection::set_busy(bool busy)
{
    if (busy != busy_) {
        busy_ = busy;
        emit status_changed();
    }
}

void GuildSection::save(core::GuildAction action)
{
    set_busy(true);
    set_status(tr("Saving…"));

    actions_.run(
        std::move(action),
        [this](const core::GuildActionResult&) {
            set_busy(false);
            set_status(tr("Saved."));
        },
        [this](const QString& message) {
            set_busy(false);
            set_status(message, true);
        });
}

const std::array<PermissionText, 8>& guild_permission_texts()
{
    static const std::array<PermissionText, 8> TEXTS { {
        { &core::GuildPermissions::manage_guild, QT_TRANSLATE_NOOP("GuildSettings", "Manage Guild"),
            QT_TRANSLATE_NOOP("GuildSettings", "Rename the guild, choose who can join and read the audit log.") },
        { &core::GuildPermissions::manage_roles, QT_TRANSLATE_NOOP("GuildSettings", "Manage Roles"),
            QT_TRANSLATE_NOOP("GuildSettings", "Create, edit and assign roles below their own highest role.") },
        { &core::GuildPermissions::manage_channels, QT_TRANSLATE_NOOP("GuildSettings", "Manage Channels"),
            QT_TRANSLATE_NOOP("GuildSettings", "Create, edit, reorder and delete channels, and set who can use them.") },
        { &core::GuildPermissions::manage_emojis, QT_TRANSLATE_NOOP("GuildSettings", "Manage Emojis"),
            QT_TRANSLATE_NOOP("GuildSettings", "Add, rename and delete the guild's custom emojis.") },
        { &core::GuildPermissions::manage_invites, QT_TRANSLATE_NOOP("GuildSettings", "Manage Invites"),
            QT_TRANSLATE_NOOP("GuildSettings", "Create and revoke invites.") },
        { &core::GuildPermissions::kick_members, QT_TRANSLATE_NOOP("GuildSettings", "Kick Members"),
            QT_TRANSLATE_NOOP("GuildSettings", "Remove members ranked below them. They can join again.") },
        { &core::GuildPermissions::ban_members, QT_TRANSLATE_NOOP("GuildSettings", "Ban Members"),
            QT_TRANSLATE_NOOP("GuildSettings", "Remove members ranked below them for good, and lift bans.") },
        { &core::GuildPermissions::moderate_voice, QT_TRANSLATE_NOOP("GuildSettings", "Moderate Voice"),
            QT_TRANSLATE_NOOP("GuildSettings", "Mute and disconnect members ranked below them in voice channels.") },
    } };

    return TEXTS;
}

const std::array<PermissionText, 8>& channel_permission_texts()
{
    static const std::array<PermissionText, 8> TEXTS { {
        { &core::GuildPermissions::view_channel, QT_TRANSLATE_NOOP("GuildSettings", "View Channels"),
            QT_TRANSLATE_NOOP("GuildSettings", "See the channel and new messages in it.") },
        { &core::GuildPermissions::read_history, QT_TRANSLATE_NOOP("GuildSettings", "Read Message History"),
            QT_TRANSLATE_NOOP("GuildSettings", "Read messages sent before they opened the channel.") },
        { &core::GuildPermissions::send_messages, QT_TRANSLATE_NOOP("GuildSettings", "Send Messages"),
            QT_TRANSLATE_NOOP("GuildSettings", "Write in the channel.") },
        { &core::GuildPermissions::manage_messages, QT_TRANSLATE_NOOP("GuildSettings", "Manage Messages"),
            QT_TRANSLATE_NOOP("GuildSettings", "Delete messages of members ranked below them.") },
        { &core::GuildPermissions::connect, QT_TRANSLATE_NOOP("GuildSettings", "Connect"),
            QT_TRANSLATE_NOOP("GuildSettings", "Join the voice channel.") },
        { &core::GuildPermissions::speak, QT_TRANSLATE_NOOP("GuildSettings", "Speak"),
            QT_TRANSLATE_NOOP("GuildSettings", "Talk in the voice channel.") },
        { &core::GuildPermissions::video, QT_TRANSLATE_NOOP("GuildSettings", "Video"),
            QT_TRANSLATE_NOOP("GuildSettings", "Share their camera in the voice channel.") },
        { &core::GuildPermissions::stream, QT_TRANSLATE_NOOP("GuildSettings", "Stream"),
            QT_TRANSLATE_NOOP("GuildSettings", "Share their screen in the voice channel.") },
    } };

    return TEXTS;
}

std::optional<bool> core::ChannelOverride::* override_field(std::size_t index)
{
    static constexpr std::array<std::optional<bool> core::ChannelOverride::*, 8> FIELDS {
        &core::ChannelOverride::view_channel,
        &core::ChannelOverride::read_history,
        &core::ChannelOverride::send_messages,
        &core::ChannelOverride::manage_messages,
        &core::ChannelOverride::connect,
        &core::ChannelOverride::speak,
        &core::ChannelOverride::video,
        &core::ChannelOverride::stream,
    };

    return FIELDS.at(index);
}

QString color_name(int color)
{
    return color == 0 ? QString { } : QColor::fromRgb(static_cast<QRgb>(color)).name();
}

QString role_label(const core::Role& role)
{
    return role.is_everyone ? QStringLiteral("@everyone") : QString::fromStdString(role.name);
}

QString member_label(const core::GuildState* state, const std::optional<std::string>& id, const std::optional<std::string>& name)
{
    if (state != nullptr && id) {
        if (const core::Member* member = find_member(state, *id)) {
            return member_name(*member);
        }
    }

    if (name && !name->empty()) {
        return QString::fromStdString(*name);
    }

    if (id) {
        return QString::fromStdString(id->substr(0, 8));
    }

    return QObject::tr("The operator");
}

int member_rank(const core::GuildState& state, const core::Member& member)
{
    int rank = 0;

    for (const auto& role : state.roles) {
        if (!role.is_everyone && std::ranges::contains(member.role_ids, role.id)) {
            rank = std::max(rank, role.position);
        }
    }

    return rank;
}

bool outranks(const core::GuildState& state, int position)
{
    return state.self.is_owner || position < state.top_role_position;
}

} // namespace binguschat::ui
