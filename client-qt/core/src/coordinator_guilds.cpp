// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "coordinator.hpp"

#include "validation.hpp"

#include "net/json.hpp"
#include "net/timestamp.hpp"

#include <algorithm>
#include <format>
#include <ranges>

namespace binguschat::core::detail {

namespace {

    // At most this many member pages per load (MEMBER_PAGE_SIZE each); larger guilds load partly.
    constexpr int MAX_MEMBER_PAGES = 25;

    // A burst of changes is written once, this long after the first.
    constexpr std::chrono::seconds STATE_SAVE_DELAY { 5 };

    Failure protocol_failure(std::string message)
    {
        return Failure { .kind = FailureKind::PROTOCOL, .code = "unexpected_response", .message = std::move(message) };
    }

    GuildPermissions to_permissions(const net::guild_api::PermissionSet& set)
    {
        return GuildPermissions {
            .manage_guild = set.manage_guild,
            .manage_roles = set.manage_roles,
            .manage_invites = set.manage_invites,
            .kick_members = set.kick_members,
            .ban_members = set.ban_members,
            .manage_channels = set.manage_channels,
            .manage_emojis = set.manage_emojis,
            .view_channel = set.view_channel,
            .read_history = set.read_history,
            .send_messages = set.send_messages,
            .manage_messages = set.manage_messages,
            .connect = set.connect,
            .speak = set.speak,
            .video = set.video,
            .stream = set.stream,
            .moderate_voice = set.moderate_voice,
        };
    }

    std::expected<Member, Failure> to_member(net::guild_api::Member&& member)
    {
        if (!is_uuid(member.id) || !std::ranges::all_of(member.role_ids, is_uuid)) {
            return std::unexpected { protocol_failure("a member has a malformed ID") };
        }

        std::optional<WallTime> joined_at;

        if (member.joined_at) {
            joined_at = net::parse_timestamp(*member.joined_at);

            if (!joined_at) {
                return std::unexpected { protocol_failure("a member has a malformed join time") };
            }
        }

        return Member {
            .id = std::move(member.id),
            .issuer = std::move(member.issuer),
            .subject = std::move(member.subject),
            .username = std::move(member.username),
            .display_name = std::move(member.display_name),
            .bio = std::move(member.bio),
            .avatar = std::move(member.avatar),
            .profile_version = member.profile_version,
            .joined_at = joined_at,
            .is_owner = member.is_owner,
            .role_ids = std::move(member.role_ids),
        };
    }

    // The snapshot as client state, after checking it belongs to the guild we hold a session with.
    std::expected<GuildState, Failure> to_state(net::guild_api::Snapshot&& snapshot, const std::string& origin,
        const std::string& guild_id)
    {
        if (snapshot.guild.origin != origin || snapshot.guild.guild_id != guild_id) {
            return std::unexpected { Failure { .kind = FailureKind::PROTOCOL,
                .code = "guild_mismatch",
                .message = std::format("the snapshot describes {} ({}), not this guild", snapshot.guild.origin,
                    snapshot.guild.guild_id) } };
        }

        auto self = to_member(std::move(snapshot.self.member));

        if (!self) {
            return std::unexpected { std::move(self.error()) };
        }

        GuildState state {
            .origin = origin,
            .guild_id = std::move(snapshot.guild.guild_id),
            .name = std::move(snapshot.guild.name),
            .membership_mode = std::move(snapshot.guild.membership_mode),
            .owner_member_id = std::move(snapshot.guild.owner_member_id),
            .icon_hash = std::move(snapshot.guild.icon_hash),
            .self = std::move(*self),
            .permissions = to_permissions(snapshot.self.permissions),
            .top_role_position = snapshot.self.top_role_position,
            .channels = { },
            .roles = { },
            .emojis = { },
            .members = { },
            .members_complete = true,
            .cursor = std::move(snapshot.cursor),
            .cached = false,
        };

        for (auto& channel : snapshot.channels) {
            if (!is_uuid(channel.id)) {
                return std::unexpected { protocol_failure("a channel has a malformed ID") };
            }

            if (channel.type != "text" && channel.type != "voice") {
                return std::unexpected { protocol_failure("a channel has an unknown type") };
            }

            Channel converted {
                .id = std::move(channel.id),
                .name = std::move(channel.name),
                .type = std::move(channel.type),
                .topic = std::move(channel.topic),
                .position = channel.position,
                .slowmode_seconds = channel.slowmode_seconds,
                .permissions = ChannelPermissions {
                    .view_channel = channel.permissions.view_channel,
                    .read_history = channel.permissions.read_history,
                    .send_messages = channel.permissions.send_messages,
                    .manage_messages = channel.permissions.manage_messages,
                    .connect = channel.permissions.connect,
                    .speak = channel.permissions.speak,
                    .video = channel.permissions.video,
                    .stream = channel.permissions.stream,
                },
                .overrides = { },
            };

            for (auto& override : channel.overrides.value_or(std::vector<net::guild_api::ChannelOverride> { })) {
                converted.overrides.push_back(ChannelOverride {
                    .role_id = std::move(override.role_id),
                    .view_channel = override.view_channel,
                    .read_history = override.read_history,
                    .send_messages = override.send_messages,
                    .manage_messages = override.manage_messages,
                    .connect = override.connect,
                    .speak = override.speak,
                    .video = override.video,
                    .stream = override.stream,
                });
            }

            state.channels.push_back(std::move(converted));
        }

        for (auto& role : snapshot.roles) {
            if (!is_uuid(role.id)) {
                return std::unexpected { protocol_failure("a role has a malformed ID") };
            }

            state.roles.push_back(Role {
                .id = std::move(role.id),
                .name = std::move(role.name),
                .color = role.color,
                .position = role.position,
                .is_everyone = role.is_everyone,
                .permissions = to_permissions(role.permissions),
            });
        }

        for (auto& emoji : snapshot.emojis) {
            if (!is_uuid(emoji.id)) {
                return std::unexpected { protocol_failure("an emoji has a malformed ID") };
            }

            if (emoji.creator_id && !is_uuid(*emoji.creator_id)) {
                emoji.creator_id.reset();
            }

            state.emojis.push_back(Emoji { .id = std::move(emoji.id), .name = std::move(emoji.name), .hash = std::move(emoji.hash), .animated = emoji.animated,
                .creator_id = std::move(emoji.creator_id) });
        }

        std::ranges::sort(state.channels, { }, [](const Channel& channel) { return std::tie(channel.position, channel.id); });
        std::ranges::sort(state.roles, std::greater { }, [](const Role& role) { return std::tie(role.position, role.id); });
        std::ranges::sort(state.emojis, { }, [](const Emoji& emoji) { return std::tie(emoji.name, emoji.id); });
        return state;
    }

} // namespace

void Coordinator::handle_refresh(RefreshGuild&& command)
{
    if (!guilds_.contains(command.origin)) {
        outbox_->push(GuildLoadFailed { command.origin,
            Failure { .kind = FailureKind::NOT_SIGNED_IN, .code = "no_guild_session", .message = "no session with this guild" } });
        return;
    }

    load_guild(command.origin);
}

void Coordinator::load_guild(const std::string& origin)
{
    if (loading_.contains(origin)) {
        reload_.insert(origin);
        return;
    }

    RequestId request = internal_request();
    loading_.insert(origin);
    flows_[request.value] = LoadFlow { .step = LoadFlow::Step::SNAPSHOT, .origin = origin, .state = nullptr, .pages = 0 };
    send_guild(request, origin, net::guild_api::snapshot(origin));
}

void Coordinator::advance(RequestId request, LoadFlow& flow, net::HttpResult&& result)
{
    auto session = guilds_.find(flow.origin);

    // The session ended while loading; GuildSessionLost already told the UI.
    if (session == guilds_.end()) {
        std::string origin = flow.origin;
        flows_.erase(request.value);
        load_finished(origin, false);
        return;
    }

    if (flow.step == LoadFlow::Step::SNAPSHOT) {
        auto snapshot = net::decode_response<net::guild_api::Snapshot>(std::move(result));

        if (!snapshot) {
            fail(request, failure_from(snapshot.error()));
            return;
        }

        auto state = to_state(std::move(*snapshot), flow.origin, session->second.guild.id);

        if (!state) {
            fail(request, std::move(state.error()));
            return;
        }

        flow.state = std::make_shared<GuildState>(std::move(*state));
        flow.step = LoadFlow::Step::MEMBERS;
        send_guild(request, flow.origin, net::guild_api::members(flow.origin, std::nullopt));
        return;
    }

    auto page = net::decode_response<std::vector<net::guild_api::Member>>(std::move(result));

    if (!page) {
        fail(request, failure_from(page.error()));
        return;
    }

    std::size_t received = page->size();

    for (auto& member : *page) {
        auto converted = to_member(std::move(member));

        if (!converted) {
            fail(request, std::move(converted.error()));
            return;
        }

        flow.state->members.push_back(std::move(*converted));
    }

    ++flow.pages;

    // A full page means there may be more.
    if (received == static_cast<std::size_t>(net::guild_api::MEMBER_PAGE_SIZE)) {
        if (flow.pages < MAX_MEMBER_PAGES) {
            send_guild(request, flow.origin, net::guild_api::members(flow.origin, flow.state->members.back().id));
            return;
        }

        flow.state->members_complete = false;
    }

    std::string origin = flow.origin;
    std::shared_ptr<const GuildState> state = std::move(flow.state);
    flows_.erase(request.value);

    // Polling resumes from here when it has no cursor of its own.
    session->second.poll.state_cursor = state->cursor;
    save_poll_stats(origin);

    publish_state(origin, std::move(state));
    flush_state(origin);
    load_finished(origin, true);
    resume_updated(origin);
}

void Coordinator::resume_updated(const std::string& origin)
{
    if (outdated_.erase(origin) == 0) {
        return;
    }

    if (auto live = live_.find(origin); live != live_.end()) {
        live->second.reconnect_at = wall_now();
    }

    unsent_.retry_now(origin, wall_now());
    reload_windows(origin);
    run_unsent();
}

void Coordinator::load_failed(const LoadFlow& flow, Failure failure)
{
    outbox_->push(GuildLoadFailed { flow.origin, std::move(failure) });

    // A failed load is not retried on its own; asking again while it ran still counts.
    load_finished(flow.origin, false);
}

void Coordinator::load_finished(const std::string& origin, bool loaded)
{
    loading_.erase(origin);

    if (reload_.erase(origin) > 0 && guilds_.contains(origin)) {
        load_guild(origin);
        return;
    }

    // A socket that is already up has no frame to say what permission changes hid or showed.
    if (loaded) {
        if (auto live = live_.find(origin); live != live_.end() && live->second.ready) {
            load_voice_states(origin);
        }
    }

    // Events that arrived on the socket meanwhile go on top of whatever state there is now.
    apply_buffered(origin);
    live_state_loaded(origin, loaded);
}

void Coordinator::apply_member_event(const std::string& origin, const net::guild_api::EventFrame& frame)
{
    auto found = states_.find(origin);

    if (found == states_.end() || !frame.resource_id) {
        return;
    }

    auto state = std::make_shared<GuildState>(*found->second);
    auto& members = state->members;
    auto existing = std::ranges::find(members, *frame.resource_id, &Member::id);
    bool permissions_changed = false;

    if (frame.type == "member.removed") {
        if (existing == members.end()) {
            return;
        }

        members.erase(existing);
    } else if (frame.type == "member.joined" || frame.type == "member.updated") {
        // Null data: the member left again before the event was sent; member.removed follows.
        auto parsed = net::parse_json<net::guild_api::Member>(frame.data.str);

        if (!parsed) {
            return;
        }

        auto member = to_member(std::move(*parsed));

        if (!member || member->id != *frame.resource_id) {
            return;
        }

        // Permissions come from the snapshot, so a change to your own roles needs a new one.
        if (member->id == state->self.id) {
            permissions_changed = member->role_ids != state->self.role_ids || member->is_owner != state->self.is_owner;
            state->self = *member;
        }

        if (existing != members.end()) {
            *existing = std::move(*member);
        } else {
            // Members are ordered by ID, as the guild pages them.
            auto position = std::ranges::upper_bound(members, member->id, { }, &Member::id);
            members.insert(position, std::move(*member));
        }
    } else {
        return;
    }

    state->cursor = frame.cursor;
    publish_state(origin, std::move(state));

    if (permissions_changed) {
        load_guild(origin);
    }
}

void Coordinator::publish_state(const std::string& origin, std::shared_ptr<const GuildState> state)
{
    states_[origin] = state;
    unsaved_states_.try_emplace(origin, wall_now() + STATE_SAVE_DELAY);
    outbox_->push(GuildStateChanged { origin, std::move(state) });
    check_profile(origin);

    if (voice_ && voice_->origin == origin) {
        apply_member_volumes(origin);
    }
}

void Coordinator::flush_state(const std::string& origin)
{
    auto unsaved = unsaved_states_.extract(origin);
    auto state = states_.find(origin);

    if (unsaved && state != states_.end()) {
        save(storage::SaveGuildState { state->second });
    }
}

void Coordinator::run_state_saves(bool everything)
{
    WallTime now = wall_now();
    std::vector<std::string> due;

    for (const auto& [origin, when] : unsaved_states_) {
        if (everything || when <= now) {
            due.push_back(origin);
        }
    }

    for (const auto& origin : due) {
        flush_state(origin);
    }
}

} // namespace binguschat::core::detail
