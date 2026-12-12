// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include "binguschat/core/time.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

// What the client knows about one guild, as loaded from its snapshot and member list. Published to
// the UI as immutable values (std::shared_ptr<const GuildState>); a change publishes a new one.
namespace binguschat::core {

// Guild-wide permissions, from the caller's roles. The server enforces them; the client uses them
// only to decide what to offer.
struct GuildPermissions {
    bool manage_guild = false;
    bool manage_roles = false;
    bool manage_invites = false;
    bool kick_members = false;
    bool ban_members = false;
    bool manage_channels = false;
    bool manage_emojis = false;
    bool view_channel = false;
    bool read_history = false;
    bool send_messages = false;
    bool manage_messages = false;

    // The role's guild-wide defaults for voice channels, and the right to moderate others in them.
    bool connect = false;
    bool speak = false;
    bool video = false;
    bool stream = false;
    bool moderate_voice = false;
};

// The caller's effective permissions in one channel, as computed by the guild.
struct ChannelPermissions {
    bool view_channel = false;
    bool read_history = false;
    bool send_messages = false;
    bool manage_messages = false;
    bool connect = false;
    bool speak = false;
    bool video = false;
    bool stream = false;
};

// A role's per-channel override; an empty value inherits the role's guild-wide setting.
struct ChannelOverride {
    std::string role_id;
    std::optional<bool> view_channel;
    std::optional<bool> read_history;
    std::optional<bool> send_messages;
    std::optional<bool> manage_messages;
    std::optional<bool> connect;
    std::optional<bool> speak;
    std::optional<bool> video;
    std::optional<bool> stream;
};

struct Channel {
    std::string id;
    std::string name;

    // "text" or "voice", fixed when the channel is created.
    std::string type = "text";
    std::optional<std::string> topic;
    int position = 0;
    int slowmode_seconds = 0;
    ChannelPermissions permissions;

    // Only present for members who may manage channels.
    std::vector<ChannelOverride> overrides;
};

struct Role {
    std::string id;
    std::string name;
    int color = 0;
    int position = 0;
    bool is_everyone = false;
    GuildPermissions permissions;
};

// A custom emoji, written `<:name:id>` in messages. `hash` names its image file (FetchGuildEmoji).
// `creator_id` is the member who uploaded it; none when the guild does not know.
struct Emoji {
    std::string id;
    std::string name;
    std::string hash;
    bool animated = false;
    std::optional<std::string> creator_id;
};

struct Member {
    std::string id;
    std::string issuer;
    std::string subject;

    // Empty until the member's identity has been proven at least once (a provisioned owner).
    std::optional<std::string> username;
    std::optional<std::string> display_name;
    std::optional<std::string> bio;
    std::optional<std::string> avatar;

    std::int64_t profile_version = 0;
    std::optional<WallTime> joined_at;
    bool is_owner = false;
    std::vector<std::string> role_ids;
};

// A member in a voice channel, as the guild reports it. Voice states change too often to live in
// GuildState: they arrive as VoiceStatesChanged, for active guilds only.
struct VoiceState {
    std::string member_id;
    std::string channel_id;
    bool self_mute = false;
    bool self_deaf = false;
    bool server_mute = false;
    bool camera = false;
    bool screen = false;
};

// How a member shows: chosen by them, or OFFLINE when no device of theirs is reporting. A user who
// chose INVISIBLE shows as OFFLINE to others.
enum class PresenceStatus {
    ONLINE,
    IDLE,
    DO_NOT_DISTURB,
    INVISIBLE,
    OFFLINE,
};

// A member who is not offline. Like voice states, presence lives outside GuildState: it arrives as
// PresencesChanged, for active guilds only.
struct MemberPresence {
    std::string member_id;
    PresenceStatus status = PresenceStatus::OFFLINE;
};

struct GuildState {
    std::string origin;
    std::string guild_id;
    std::string name;
    std::string membership_mode;
    std::optional<std::string> owner_member_id;

    // The SHA-256 of the guild's picture, which names its file (FetchGuildIcon); unset without one.
    std::optional<std::string> icon_hash;

    // The signed-in member, with guild-wide permissions and the position of their highest role.
    Member self;
    GuildPermissions permissions;
    int top_role_position = 0;

    // Visible channels by position; roles from highest to lowest.
    std::vector<Channel> channels;
    std::vector<Role> roles;

    // The guild's custom emojis by name.
    std::vector<Emoji> emojis;

    // Active members by ID. False when the guild had more than the client loads at once.
    std::vector<Member> members;
    bool members_complete = true;

    // The event cursor this state reflects; live events resume after it.
    std::string cursor;

    // True for the copy saved on this device, restored at startup, until the guild's own loads. A
    // cached state may be out of date; it is replaced, never resumed from.
    bool cached = false;
};

} // namespace binguschat::core
