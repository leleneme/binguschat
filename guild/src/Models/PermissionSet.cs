// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Guild.Database.Models;

namespace Binguschat.Guild.Models;

/// <summary>
/// Guild-wide permissions, one flag per role column. Adding a permission means a column on
/// <see cref="Role"/> plus a line in each member below. The channel permissions here are the
/// guild-wide values channels inherit unless a channel overrides them.
/// </summary>
public sealed record PermissionSet(
    bool ManageGuild,
    bool ManageRoles,
    bool ManageInvites,
    bool KickMembers,
    bool BanMembers,
    bool ManageChannels,
    bool ModerateVoice,
    bool ViewChannel,
    bool ReadHistory,
    bool SendMessages,
    bool ManageMessages,
    bool Connect,
    bool Speak,
    bool Video,
    bool Stream)
{
    public static readonly PermissionSet None = new(false, false, false, false, false, false, false, false, false, false, false, false, false, false, false);
    public static readonly PermissionSet All = new(true, true, true, true, true, true, true, true, true, true, true, true, true, true, true);

    /// <summary>What a new role has before any permissions are set.</summary>
    public static readonly PermissionSet NewRole = None with { Connect = true, Speak = true };

    public static PermissionSet Of(Role role) => new(
        role.ManageGuild, role.ManageRoles, role.ManageInvites, role.KickMembers, role.BanMembers,
        role.ManageChannels, role.ModerateVoice, role.ViewChannel, role.ReadHistory, role.SendMessages, role.ManageMessages,
        role.Connect, role.Speak, role.Video, role.Stream);

    public PermissionSet Union(PermissionSet other) => new(
        ManageGuild || other.ManageGuild,
        ManageRoles || other.ManageRoles,
        ManageInvites || other.ManageInvites,
        KickMembers || other.KickMembers,
        BanMembers || other.BanMembers,
        ManageChannels || other.ManageChannels,
        ModerateVoice || other.ModerateVoice,
        ViewChannel || other.ViewChannel,
        ReadHistory || other.ReadHistory,
        SendMessages || other.SendMessages,
        ManageMessages || other.ManageMessages,
        Connect || other.Connect,
        Speak || other.Speak,
        Video || other.Video,
        Stream || other.Stream);

    /// <summary>True when every permission <paramref name="granted"/> adds beyond <paramref name="current"/> is one this set has.</summary>
    public bool CanGrant(PermissionSet current, PermissionSet granted) =>
        (!granted.ManageGuild || current.ManageGuild || ManageGuild) &&
        (!granted.ManageRoles || current.ManageRoles || ManageRoles) &&
        (!granted.ManageInvites || current.ManageInvites || ManageInvites) &&
        (!granted.KickMembers || current.KickMembers || KickMembers) &&
        (!granted.BanMembers || current.BanMembers || BanMembers) &&
        (!granted.ManageChannels || current.ManageChannels || ManageChannels) &&
        (!granted.ModerateVoice || current.ModerateVoice || ModerateVoice) &&
        (!granted.ViewChannel || current.ViewChannel || ViewChannel) &&
        (!granted.ReadHistory || current.ReadHistory || ReadHistory) &&
        (!granted.SendMessages || current.SendMessages || SendMessages) &&
        (!granted.ManageMessages || current.ManageMessages || ManageMessages) &&
        (!granted.Connect || current.Connect || Connect) &&
        (!granted.Speak || current.Speak || Speak) &&
        (!granted.Video || current.Video || Video) &&
        (!granted.Stream || current.Stream || Stream);

    public void ApplyTo(Role role)
    {
        role.ManageGuild = ManageGuild;
        role.ManageRoles = ManageRoles;
        role.ManageInvites = ManageInvites;
        role.KickMembers = KickMembers;
        role.BanMembers = BanMembers;
        role.ManageChannels = ManageChannels;
        role.ModerateVoice = ModerateVoice;
        role.ViewChannel = ViewChannel;
        role.ReadHistory = ReadHistory;
        role.SendMessages = SendMessages;
        role.ManageMessages = ManageMessages;
        role.Connect = Connect;
        role.Speak = Speak;
        role.Video = Video;
        role.Stream = Stream;
    }
}

/// <summary>A partial permission update: omitted (null) permissions keep their current value.</summary>
public sealed record PermissionPatch(
    bool? ManageGuild = null,
    bool? ManageRoles = null,
    bool? ManageInvites = null,
    bool? KickMembers = null,
    bool? BanMembers = null,
    bool? ManageChannels = null,
    bool? ModerateVoice = null,
    bool? ViewChannel = null,
    bool? ReadHistory = null,
    bool? SendMessages = null,
    bool? ManageMessages = null,
    bool? Connect = null,
    bool? Speak = null,
    bool? Video = null,
    bool? Stream = null)
{
    public PermissionSet ApplyTo(PermissionSet current) => new(
        ManageGuild ?? current.ManageGuild,
        ManageRoles ?? current.ManageRoles,
        ManageInvites ?? current.ManageInvites,
        KickMembers ?? current.KickMembers,
        BanMembers ?? current.BanMembers,
        ManageChannels ?? current.ManageChannels,
        ModerateVoice ?? current.ModerateVoice,
        ViewChannel ?? current.ViewChannel,
        ReadHistory ?? current.ReadHistory,
        SendMessages ?? current.SendMessages,
        ManageMessages ?? current.ManageMessages,
        Connect ?? current.Connect,
        Speak ?? current.Speak,
        Video ?? current.Video,
        Stream ?? current.Stream);
}

/// <summary>A member's effective permissions in one channel, after overrides.</summary>
public sealed record ChannelPermissions(
    bool ViewChannel,
    bool ReadHistory,
    bool SendMessages,
    bool ManageMessages,
    bool Connect,
    bool Speak,
    bool Video,
    bool Stream)
{
    public static readonly ChannelPermissions None = new(false, false, false, false, false, false, false, false);
    public static readonly ChannelPermissions All = new(true, true, true, true, true, true, true, true);
}
