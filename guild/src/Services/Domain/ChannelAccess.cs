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
public sealed class ChannelAccess(GuildDbContext db, GuildAdministration administration)
{
    /// <summary>Permissions in every live channel, or only <paramref name="channelId"/> when given.</summary>
    public async Task<Dictionary<Guid, ChannelPermissions>> ForMemberAsync(
        Guid memberId, Rank rank, CancellationToken cancellationToken, Guid? channelId = null)
    {
        var channels = await db.Channels
            .Where(channel => channel.DeletedAt == null && (channelId == null || channel.Id == channelId))
            .Select(channel => channel.Id)
            .ToListAsync(cancellationToken);

        if (rank.IsOwner)
        {
            return channels.ToDictionary(id => id, _ => ChannelPermissions.All);
        }

        var roles = await administration.RolesOfAsync(memberId, cancellationToken);
        var roleIds = roles.Select(role => role.Id).ToList();

        var overrides = await db.ChannelRoleOverrides
            .Where(item => roleIds.Contains(item.RoleId) && (channelId == null || item.ChannelId == channelId))
            .ToListAsync(cancellationToken);

        var byChannel = overrides.ToLookup(item => item.ChannelId);
        return channels.ToDictionary(id => id, id => Resolve(roles, byChannel[id]));
    }

    public async Task<ChannelPermissions?> InChannelAsync(Actor actor, Guid channelId, CancellationToken cancellationToken)
    {
        var access = await ForMemberAsync(actor.MemberId, actor.Rank, cancellationToken, channelId);
        return access.TryGetValue(channelId, out var permissions) ? permissions : null;
    }

    public static ChannelPermissions Resolve(IEnumerable<Role> roles, IEnumerable<ChannelRoleOverride> overrides)
    {
        var byRole = overrides.ToDictionary(item => item.RoleId);
        bool view = false, read = false, send = false, manage = false;

        foreach (var role in roles)
        {
            var item = byRole.GetValueOrDefault(role.Id);
            view |= item?.ViewChannel ?? role.ViewChannel;
            read |= item?.ReadHistory ?? role.ReadHistory;
            send |= item?.SendMessages ?? role.SendMessages;
            manage |= item?.ManageMessages ?? role.ManageMessages;
        }

        return view ? new ChannelPermissions(true, read, send, manage) : ChannelPermissions.None;
    }
}
