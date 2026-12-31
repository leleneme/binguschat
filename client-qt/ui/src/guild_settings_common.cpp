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
        failed(qtTrId("permission.client_busy_try_again"));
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
    set_status(qtTrId("permission.saving"));

    actions_.run(
        std::move(action),
        [this](const core::GuildActionResult&) {
            set_busy(false);
            set_status(qtTrId("permission.saved"));
        },
        [this](const QString& message) {
            set_busy(false);
            set_status(message, true);
        });
}

const std::array<PermissionText, 8>& guild_permission_texts()
{
    static const std::array<PermissionText, 8> TEXTS { {
        { &core::GuildPermissions::manage_guild, QT_TRID_NOOP("permission.manage_guild"),
            QT_TRID_NOOP("permission.rename_guild_choose_who") },
        { &core::GuildPermissions::manage_roles, QT_TRID_NOOP("permission.manage_roles"),
            QT_TRID_NOOP("permission.create_edit_assign_roles") },
        { &core::GuildPermissions::manage_channels, QT_TRID_NOOP("permission.manage_channels"),
            QT_TRID_NOOP("permission.create_edit_reorder_delete") },
        { &core::GuildPermissions::manage_emojis, QT_TRID_NOOP("permission.manage_emojis"),
            QT_TRID_NOOP("permission.add_rename_delete_guild") },
        { &core::GuildPermissions::manage_invites, QT_TRID_NOOP("permission.manage_invites"),
            QT_TRID_NOOP("permission.create_revoke_invites") },
        { &core::GuildPermissions::kick_members, QT_TRID_NOOP("permission.kick_members"),
            QT_TRID_NOOP("permission.remove_members_ranked_below") },
        { &core::GuildPermissions::ban_members, QT_TRID_NOOP("permission.ban_members"),
            QT_TRID_NOOP("permission.remove_members_ranked_below_for") },
        { &core::GuildPermissions::moderate_voice, QT_TRID_NOOP("permission.moderate_voice"),
            QT_TRID_NOOP("permission.mute_disconnect_members_ranked") },
    } };

    return TEXTS;
}

const std::array<PermissionText, 8>& channel_permission_texts()
{
    static const std::array<PermissionText, 8> TEXTS { {
        { &core::GuildPermissions::view_channel, QT_TRID_NOOP("permission.view_channels"),
            QT_TRID_NOOP("permission.see_channel_new_messages") },
        { &core::GuildPermissions::read_history, QT_TRID_NOOP("permission.read_message_history"),
            QT_TRID_NOOP("permission.read_messages_sent_before") },
        { &core::GuildPermissions::send_messages, QT_TRID_NOOP("permission.send_messages"),
            QT_TRID_NOOP("permission.write_in_channel") },
        { &core::GuildPermissions::manage_messages, QT_TRID_NOOP("permission.manage_messages"),
            QT_TRID_NOOP("permission.delete_messages_members_ranked") },
        { &core::GuildPermissions::connect, QT_TRID_NOOP("permission.connect"),
            QT_TRID_NOOP("permission.join_voice_channel") },
        { &core::GuildPermissions::speak, QT_TRID_NOOP("permission.speak"),
            QT_TRID_NOOP("permission.talk_in_voice_channel") },
        { &core::GuildPermissions::video, QT_TRID_NOOP("permission.video"),
            QT_TRID_NOOP("permission.share_camera_in_voice") },
        { &core::GuildPermissions::stream, QT_TRID_NOOP("permission.stream"),
            QT_TRID_NOOP("permission.share_screen_in_voice") },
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

    return qtTrId("permission.operator");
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
