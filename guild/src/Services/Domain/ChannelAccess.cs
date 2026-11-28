// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Guild.Database;
using Binguschat.Guild.Database.Models;
using Binguschat.Guild.Models;
using Microsoft.EntityFrameworkCore;

namespace Binguschat.Guild.Services.Domain;

/// <summary>
/// Resolves effective channel permissions. For each of the member's roles (everyone included), a channel
/// override replaces the role's guild-wide value when it is not null; the results are combined by union.
/// A false on one role never cancels a true from another. Without view_channel, nothing else applies.
/// The owner has every permission in every channel.
/// </summary>
public sealed class ChannelAccess(GuildDbContext db)
{
    /// <summary>Permissions in every live channel, or only <paramref name="channelId"/> when given.</summary>
    public async Task<Dictionary<Guid, ChannelPermissions>> ForMemberAsync(
        Guid memberId, CancellationToken cancellationToken, Guid? channelId = null) =>
        (await ForMembersAsync([memberId], channelId, cancellationToken))[memberId];

    /// <summary>The live channels each member can view.</summary>
    public async Task<Dictionary<Guid, HashSet<Guid>>> VisibleChannelsAsync(
        IReadOnlyCollection<Guid> memberIds, CancellationToken cancellationToken) =>
        (await ForMembersAsync(memberIds, null, cancellationToken)).ToDictionary(
            member => member.Key,
            member => member.Value.Where(channel => channel.Value.ViewChannel).Select(channel => channel.Key).ToHashSet());

    /// <summary>The members, of those given, who can view the channel.</summary>
    public async Task<HashSet<Guid>> ViewersAsync(IReadOnlyCollection<Guid> memberIds, Guid channelId, CancellationToken cancellationToken) =>
        (await ForMembersAsync(memberIds, channelId, cancellationToken))
            .Where(member => member.Value.TryGetValue(channelId, out var permissions) && permissions.ViewChannel)
            .Select(member => member.Key).ToHashSet();

    /// <summary>Each member's permissions in the channel; members are missing if the channel no longer exists.</summary>
    public async Task<Dictionary<Guid, ChannelPermissions>> InChannelAsync(
        IReadOnlyCollection<Guid> memberIds, Guid channelId, CancellationToken cancellationToken)
    {
        var access = await ForMembersAsync(memberIds, channelId, cancellationToken);

        return access.Where(member => member.Value.ContainsKey(channelId))
            .ToDictionary(member => member.Key, member => member.Value[channelId]);
    }

    public async Task<ChannelPermissions?> InChannelAsync(Actor actor, Guid channelId, CancellationToken cancellationToken)
    {
        var access = await ForMemberAsync(actor.MemberId, cancellationToken, channelId);
        return access.TryGetValue(channelId, out var permissions) ? permissions : null;
    }

    private async Task<Dictionary<Guid, Dictionary<Guid, ChannelPermissions>>> ForMembersAsync(
        IReadOnlyCollection<Guid> memberIds, Guid? channelId, CancellationToken cancellationToken)
    {
        var ownerId = await db.GuildSettings.Select(guild => guild.OwnerMemberId).SingleAsync(cancellationToken);

        var channels = await db.Channels
            .Where(channel => channel.DeletedAt == null && (channelId == null || channel.Id == channelId))
            .Select(channel => channel.Id)
            .ToListAsync(cancellationToken);

        var assigned = await db.MemberRoles.Where(item => memberIds.Contains(item.MemberId)).ToListAsync(cancellationToken);
        var assignedIds = assigned.Select(item => item.RoleId).Distinct().ToList();

        // The everyone role (position 0) applies to every member.
        var roles = await db.Roles.Where(role => role.Position == 0 || assignedIds.Contains(role.Id))
            .ToDictionaryAsync(role => role.Id, cancellationToken);

        var roleIds = roles.Keys.ToList();
        var overrides = (await db.ChannelRoleOverrides
            .Where(item => roleIds.Contains(item.RoleId) && (channelId == null || item.ChannelId == channelId))
            .ToListAsync(cancellationToken))
            .ToLookup(item => item.ChannelId);

        var everyone = roles.Values.Where(role => role.Position == 0).ToList();
        var byMember = assigned.ToLookup(item => item.MemberId, item => roles[item.RoleId]);
        var result = new Dictionary<Guid, Dictionary<Guid, ChannelPermissions>>();

        foreach (var memberId in memberIds)
        {
            var memberRoles = everyone.Concat(byMember[memberId]).ToList();

            result[memberId] = channels.ToDictionary(id => id, id => memberId == ownerId
                ? ChannelPermissions.All
                : Resolve(memberRoles, overrides[id]));
        }

        return result;
    }

    public static ChannelPermissions Resolve(IEnumerable<Role> roles, IEnumerable<ChannelRoleOverride> overrides)
    {
        var byRole = overrides.ToDictionary(item => item.RoleId);
        bool view = false, read = false, send = false, manage = false, connect = false, speak = false, video = false, stream = false;

        foreach (var role in roles)
        {
            var item = byRole.GetValueOrDefault(role.Id);
            view |= item?.ViewChannel ?? role.ViewChannel;
            read |= item?.ReadHistory ?? role.ReadHistory;
            send |= item?.SendMessages ?? role.SendMessages;
            manage |= item?.ManageMessages ?? role.ManageMessages;
            connect |= item?.Connect ?? role.Connect;
            speak |= item?.Speak ?? role.Speak;
            video |= item?.Video ?? role.Video;
            stream |= item?.Stream ?? role.Stream;
        }

        return view ? new ChannelPermissions(true, read, send, manage, connect, speak, video, stream) : ChannelPermissions.None;
    }
}
