// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

namespace Binguschat.Guild.Models;

public static class EventTypes
{
    public const string GuildUpdated = "guild.updated";
    public const string ChannelCreated = "channel.created";
    public const string ChannelUpdated = "channel.updated";
    public const string ChannelDeleted = "channel.deleted";
    public const string ChannelPermissionsUpdated = "channel.permissions_updated";
    public const string RoleCreated = "role.created";
    public const string RoleUpdated = "role.updated";
    public const string RoleDeleted = "role.deleted";
    public const string EmojiCreated = "emoji.created";
    public const string EmojiUpdated = "emoji.updated";
    public const string EmojiDeleted = "emoji.deleted";
    public const string MemberJoined = "member.joined";
    public const string MemberUpdated = "member.updated";
    public const string MemberRemoved = "member.removed";
    public const string MessageCreated = "message.created";
    public const string MessageUpdated = "message.updated";
    public const string MessageDeleted = "message.deleted";
    public const string MessageReactionsUpdated = "message.reactions_updated";
    public const string MessageEmbedsUpdated = "message.embeds_updated";
    public const string MessagePinned = "message.pinned";
    public const string MessageUnpinned = "message.unpinned";
}
