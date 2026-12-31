// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "coordinator.hpp"

#include "binguschat/core/overloaded.hpp"
#include "net/timestamp.hpp"
#include "validation.hpp"

#include <algorithm>
#include <initializer_list>
#include <string_view>
#include <utility>

namespace binguschat::core::detail {

namespace {

    struct Planned {
        net::HttpRequest request;
        ManageAnswer answer = ManageAnswer::NOTHING;

        // The change shows in the guild's state.
        bool reload = false;
    };

    Failure invalid(std::string message)
    {
        return Failure { .kind = FailureKind::INVALID_INPUT, .code = "invalid_input", .message = std::move(message) };
    }

    Failure unsupported_image(std::string message)
    {
        return Failure { .kind = FailureKind::INVALID_INPUT, .code = "unsupported_media_type", .message = std::move(message) };
    }

    Failure unexpected(std::string message)
    {
        return Failure { .kind = FailureKind::PROTOCOL, .code = "unexpected_response", .message = std::move(message) };
    }

    net::guild_api::PermissionSet to_wire(const GuildPermissions& permissions)
    {
        return net::guild_api::PermissionSet {
            .manage_guild = permissions.manage_guild,
            .manage_roles = permissions.manage_roles,
            .manage_invites = permissions.manage_invites,
            .kick_members = permissions.kick_members,
            .ban_members = permissions.ban_members,
            .manage_channels = permissions.manage_channels,
            .manage_emojis = permissions.manage_emojis,
            .view_channel = permissions.view_channel,
            .read_history = permissions.read_history,
            .send_messages = permissions.send_messages,
            .manage_messages = permissions.manage_messages,
            .connect = permissions.connect,
            .speak = permissions.speak,
            .video = permissions.video,
            .stream = permissions.stream,
            .moderate_voice = permissions.moderate_voice,
        };
    }

    std::optional<std::string> non_empty(std::string text)
    {
        return text.empty() ? std::nullopt : std::optional { std::move(text) };
    }

    std::expected<Planned, Failure> plan(const std::string& origin, GuildAction&& action)
    {
        namespace api = net::guild_api;

        auto ids = [](std::initializer_list<std::string_view> values) { return std::ranges::all_of(values, is_uuid); };
        auto reloading = [](net::HttpRequest request, ManageAnswer answer = ManageAnswer::NOTHING) { return Planned { std::move(request), answer, true }; };
        auto bad_id = std::unexpected { invalid("not a valid ID") };

        return std::visit(Overloaded {
                              [&](manage::UpdateGuild& update) -> std::expected<Planned, Failure> {
                                  return reloading(api::update_guild(origin, { std::move(update.name), std::move(update.membership_mode) }));
                              },
                              [&](manage::SetGuildIcon& set) -> std::expected<Planned, Failure> {
                                  if (set.content_type != "image/png" && set.content_type != "image/jpeg" && set.content_type != "image/webp") {
                                      return std::unexpected { unsupported_image("a guild picture is a PNG, JPEG or WebP image") };
                                  }

                                  return reloading(api::set_icon(origin, std::move(set.image), set.content_type));
                              },
                              [&](manage::RemoveGuildIcon&) -> std::expected<Planned, Failure> {
                                  return reloading(api::remove_icon(origin));
                              },
                              [&](manage::CreateEmoji& create) -> std::expected<Planned, Failure> {
                                  if (create.content_type != "image/png" && create.content_type != "image/jpeg" && create.content_type != "image/webp" && create.content_type != "image/gif") {
                                      return std::unexpected { unsupported_image("an emoji is a PNG, JPEG, WebP or GIF image") };
                                  }

                                  return reloading(api::create_emoji(origin, create.name, std::move(create.image), create.content_type), ManageAnswer::CREATED);
                              },
                              [&](manage::RenameEmoji& rename) -> std::expected<Planned, Failure> {
                                  if (!ids({ rename.emoji_id })) {
                                      return bad_id;
                                  }

                                  return reloading(api::rename_emoji(origin, rename.emoji_id, rename.name));
                              },
                              [&](manage::DeleteEmoji& remove) -> std::expected<Planned, Failure> {
                                  if (!ids({ remove.emoji_id })) {
                                      return bad_id;
                                  }

                                  return reloading(api::delete_emoji(origin, remove.emoji_id));
                              },
                              [&](manage::CreateChannel& create) -> std::expected<Planned, Failure> {
                                  return reloading(api::create_channel(origin,
                                                       { std::move(create.name), non_empty(std::move(create.topic)), create.slowmode_seconds, std::move(create.type) }),
                                      ManageAnswer::CREATED);
                              },
                              [&](manage::UpdateChannel& update) -> std::expected<Planned, Failure> {
                                  if (!ids({ update.channel_id })) {
                                      return bad_id;
                                  }

                                  return reloading(api::update_channel(origin, update.channel_id,
                                      { std::move(update.name), std::move(update.topic), update.position, update.slowmode_seconds }));
                              },
                              [&](manage::DeleteChannel& remove) -> std::expected<Planned, Failure> {
                                  if (!ids({ remove.channel_id })) {
                                      return bad_id;
                                  }

                                  return reloading(api::delete_channel(origin, remove.channel_id));
                              },
                              [&](manage::SetChannelOverride& set) -> std::expected<Planned, Failure> {
                                  if (!ids({ set.channel_id, set.value.role_id })) {
                                      return bad_id;
                                  }

                                  const ChannelOverride& value = set.value;
                                  return reloading(api::set_channel_override(origin, set.channel_id, value.role_id,
                                      { value.view_channel, value.read_history, value.send_messages, value.manage_messages, value.connect, value.speak,
                                          value.video, value.stream }));
                              },
                              [&](manage::CreateRole& create) -> std::expected<Planned, Failure> {
                                  return reloading(api::create_role(origin, { std::move(create.name), create.color, to_wire(create.permissions) }),
                                      ManageAnswer::CREATED);
                              },
                              [&](manage::UpdateRole& update) -> std::expected<Planned, Failure> {
                                  if (!ids({ update.role_id })) {
                                      return bad_id;
                                  }

                                  std::optional<api::PermissionSet> permissions;

                                  if (update.permissions) {
                                      permissions = to_wire(*update.permissions);
                                  }

                                  return reloading(api::update_role(origin, update.role_id,
                                      { std::move(update.name), update.color, update.position, permissions }));
                              },
                              [&](manage::DeleteRole& remove) -> std::expected<Planned, Failure> {
                                  if (!ids({ remove.role_id })) {
                                      return bad_id;
                                  }

                                  return reloading(api::delete_role(origin, remove.role_id));
                              },
                              [&](manage::SetMemberRoles& set) -> std::expected<Planned, Failure> {
                                  if (!ids({ set.member_id }) || !std::ranges::all_of(set.role_ids, is_uuid)) {
                                      return bad_id;
                                  }

                                  return reloading(api::set_member_roles(origin, set.member_id, { std::move(set.role_ids) }));
                              },
                              [&](manage::KickMember& kick) -> std::expected<Planned, Failure> {
                                  if (!ids({ kick.member_id })) {
                                      return bad_id;
                                  }

                                  return reloading(api::kick_member(origin, kick.member_id));
                              },
                              [&](manage::BanMember& ban) -> std::expected<Planned, Failure> {
                                  if (!ids({ ban.member_id })) {
                                      return bad_id;
                                  }

                                  return reloading(api::ban_member(origin, ban.member_id, { std::move(ban.reason) }));
                              },
                              [&](manage::UnbanMember& unban) -> std::expected<Planned, Failure> {
                                  if (!ids({ unban.member_id })) {
                                      return bad_id;
                                  }

                                  return Planned { api::unban_member(origin, unban.member_id) };
                              },
                              [&](manage::ListBans&) -> std::expected<Planned, Failure> {
                                  return Planned { api::bans(origin), ManageAnswer::BANS };
                              },
                              [&](manage::ListInvites&) -> std::expected<Planned, Failure> {
                                  return Planned { api::invites(origin), ManageAnswer::INVITES };
                              },
                              [&](manage::CreateInvite& create) -> std::expected<Planned, Failure> {
                                  return Planned { api::create_invite(origin, { create.max_uses, create.expires_in.count() }), ManageAnswer::INVITE };
                              },
                              [&](manage::RevokeInvite& revoke) -> std::expected<Planned, Failure> {
                                  if (!ids({ revoke.invite_id })) {
                                      return bad_id;
                                  }

                                  return Planned { api::revoke_invite(origin, revoke.invite_id) };
                              },
                              [&](manage::ListAudit& list) -> std::expected<Planned, Failure> {
                                  if (list.before && !is_uuid(*list.before)) {
                                      return bad_id;
                                  }

                                  return Planned { api::audit(origin, list.before), ManageAnswer::AUDIT };
                              },
                              [&](manage::ServerMuteVoice& mute) -> std::expected<Planned, Failure> {
                                  if (!ids({ mute.channel_id, mute.member_id })) {
                                      return bad_id;
                                  }

                                  return Planned { api::set_voice_server_mute(origin, mute.channel_id, mute.member_id, { mute.muted }) };
                              },
                              [&](manage::DisconnectVoice& disconnect) -> std::expected<Planned, Failure> {
                                  if (!ids({ disconnect.channel_id, disconnect.member_id })) {
                                      return bad_id;
                                  }

                                  return Planned { api::disconnect_voice_member(origin, disconnect.channel_id, disconnect.member_id) };
                              },
                          },
            action);
    }

    template <typename T>
    std::expected<T, Failure> decode(net::HttpResult&& result)
    {
        auto value = net::decode_response<T>(std::move(result));

        if (!value) {
            return std::unexpected { failure_from(value.error()) };
        }

        return std::move(*value);
    }

    std::expected<GuildActionResult, Failure> bans(std::vector<net::guild_api::BanData>&& data)
    {
        std::vector<Ban> bans;

        for (auto& ban : data) {
            auto created = net::parse_timestamp(ban.created_at);

            if (!is_uuid(ban.member_id) || !created) {
                return std::unexpected { unexpected("invalid ban") };
            }

            bans.push_back({ .member_id = std::move(ban.member_id), .username = std::move(ban.username), .display_name = std::move(ban.display_name),
                .reason = std::move(ban.reason), .created_by_member_id = std::move(ban.created_by_member_id), .created_at = *created });
        }

        return bans;
    }

    std::expected<GuildActionResult, Failure> invites(std::vector<net::guild_api::InviteData>&& data)
    {
        std::vector<Invite> invites;

        for (auto& invite : data) {
            auto created = net::parse_timestamp(invite.created_at);
            auto expires = net::parse_timestamp(invite.expires_at);

            if (!is_uuid(invite.id) || !created || !expires) {
                return std::unexpected { unexpected("invalid invite") };
            }

            invites.push_back({ .id = std::move(invite.id), .created_by_member_id = std::move(invite.created_by_member_id),
                .remaining_uses = invite.remaining_uses, .created_at = *created, .expires_at = *expires });
        }

        return invites;
    }

    std::expected<GuildActionResult, Failure> audit(std::vector<net::guild_api::AuditEntryData>&& data)
    {
        AuditPage page { .entries = { }, .more = data.size() >= static_cast<std::size_t>(net::guild_api::AUDIT_PAGE_SIZE) };

        for (auto& entry : data) {
            auto created = net::parse_timestamp(entry.created_at);

            if (!is_uuid(entry.id) || entry.action.empty() || !created) {
                return std::unexpected { unexpected("invalid audit entry") };
            }

            page.entries.push_back({ .id = std::move(entry.id), .action = std::move(entry.action),
                .actor_member_id = std::move(entry.actor_member_id), .actor_name = std::move(entry.actor_name),
                .target_member_id = std::move(entry.target_member_id), .target_member_name = std::move(entry.target_member_name),
                .target_role_id = std::move(entry.target_role_id), .target_role_name = std::move(entry.target_role_name),
                .target_channel_id = std::move(entry.target_channel_id), .target_channel_name = std::move(entry.target_channel_name),
                .created_at = *created });
        }

        return page;
    }

    std::expected<GuildActionResult, Failure> answer(ManageAnswer kind, net::HttpResult&& result)
    {
        namespace api = net::guild_api;

        switch (kind) {
        case ManageAnswer::NOTHING:
            return decode<net::NoContent>(std::move(result)).transform([](auto&&) { return GuildActionResult { }; });
        case ManageAnswer::CREATED:
            return decode<api::Created>(std::move(result)).and_then([](api::Created&& created) -> std::expected<GuildActionResult, Failure> {
                if (!is_uuid(created.id)) {
                    return std::unexpected { unexpected("invalid ID") };
                }

                return CreatedId { std::move(created.id) };
            });
        case ManageAnswer::BANS:
            return decode<std::vector<api::BanData>>(std::move(result)).and_then(bans);
        case ManageAnswer::INVITES:
            return decode<std::vector<api::InviteData>>(std::move(result)).and_then(invites);
        case ManageAnswer::INVITE:
            return decode<api::CreatedInviteData>(std::move(result)).and_then([](api::CreatedInviteData&& created) -> std::expected<GuildActionResult, Failure> {
                auto expires = net::parse_timestamp(created.expires_at);

                if (created.invite.empty() || !is_uuid(created.id) || !expires) {
                    return std::unexpected { unexpected("invalid invite") };
                }

                return CreatedInvite { .code = std::move(created.invite), .id = std::move(created.id), .remaining_uses = created.remaining_uses,
                    .expires_at = *expires };
            });
        case ManageAnswer::AUDIT:
            return decode<std::vector<api::AuditEntryData>>(std::move(result)).and_then(audit);
        }

        std::unreachable();
    }

} // namespace

void Coordinator::handle_manage(ManageGuild&& command)
{
    if (!guilds_.contains(command.origin)) {
        outbox_->push(GuildActionFailed { command.request, command.origin, invalid("not a member of that guild") });
        return;
    }

    auto planned = plan(command.origin, std::move(command.action));

    if (!planned) {
        outbox_->push(GuildActionFailed { command.request, command.origin, std::move(planned.error()) });
        return;
    }

    flows_[command.request.value] = ManageFlow { .origin = command.origin, .answer = planned->answer, .reload = planned->reload };
    send_guild(command.request, command.origin, std::move(planned->request));
}

void Coordinator::advance(RequestId request, ManageFlow& flow, net::HttpResult&& result)
{
    auto done = answer(flow.answer, std::move(result));

    if (!done) {
        fail(request, std::move(done.error()));
        return;
    }

    ManageFlow finished = std::move(flow);
    flows_.erase(request.value);

    if (finished.reload) {
        load_guild(finished.origin);
    }

    outbox_->push(GuildActionDone { request, std::move(finished.origin), std::move(*done) });
}

void Coordinator::handle_leave(LeaveGuild&& command)
{
    if (!guilds_.contains(command.origin)) {
        outbox_->push(GuildLeaveFailed { command.request, command.origin, invalid("not a member of that guild") });
        return;
    }

    flows_[command.request.value] = LeaveFlow { .origin = command.origin };
    send_guild(command.request, command.origin, net::guild_api::leave(command.origin));
}

void Coordinator::advance(RequestId request, LeaveFlow& flow, net::HttpResult&& result)
{
    auto left = net::decode_response<net::NoContent>(std::move(result));

    if (!left) {
        fail(request, failure_from(left.error()));
        return;
    }

    std::string origin = std::move(flow.origin);
    flows_.erase(request.value);

    // The guild may already be gone if the leave raced a loss; the user still left.
    if (guilds_.contains(origin)) {
        forget_guild(origin, invalid("left the guild"), GuildLeft { request, origin });
        return;
    }

    outbox_->push(GuildLeft { request, std::move(origin) });
}

} // namespace binguschat::core::detail
