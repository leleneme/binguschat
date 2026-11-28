// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Globalization;
using Binguschat.Guild.Database;
using Binguschat.Guild.Database.Models;
using Binguschat.Guild.Models;
using Binguschat.Guild.Services.Domain;
using Microsoft.EntityFrameworkCore;

namespace Binguschat.Guild.Services.Events;

/// <summary>Turns committed events into the frames clients receive, using current state.</summary>
public sealed class EventHydrator(GuildDbContext db, MessageService messageService, MemberService memberService, GuildService guildService)
{
    /// <summary>Builds each event's data from current state, so deleted or changed content is never replayed.</summary>
    public async Task<Dictionary<long, object?>> HydrateAsync(List<GuildEvent> events, CancellationToken cancellationToken)
    {
        List<Guid> Ids(Func<GuildEvent, bool> select) =>
            events.Where(select).Select(item => item.ResourceId).OfType<Guid>().Distinct().ToList();

        var messageIds = Ids(item => item.Type.StartsWith("message.", StringComparison.Ordinal));
        var channelIds = Ids(item => item.Type is EventTypes.ChannelCreated or EventTypes.ChannelUpdated);
        var roleIds = Ids(item => item.Type is EventTypes.RoleCreated or EventTypes.RoleUpdated);
        var memberIds = Ids(item => item.Type is EventTypes.MemberJoined or EventTypes.MemberUpdated);

        var messageRows = await db.Messages.Where(item => messageIds.Contains(item.Id)).ToListAsync(cancellationToken);
        var messages = (await messageService.DescribeAsync(messageRows, cancellationToken))
            .ToDictionary(item => item.Id);
        var channels = await db.Channels.Where(item => channelIds.Contains(item.Id) && item.DeletedAt == null)
            .ToDictionaryAsync(item => item.Id, cancellationToken);
        var roles = await db.Roles.Where(item => roleIds.Contains(item.Id)).ToDictionaryAsync(item => item.Id, cancellationToken);

        var members = memberIds.Count == 0 ? [] : (await memberService
            .DescribeAsync(await db.Members.Where(item => memberIds.Contains(item.Id) && item.State == MemberStates.Active).ToListAsync(cancellationToken),
                cancellationToken)).ToDictionary(item => item.Id);

        var guild = events.Any(item => item.Type == EventTypes.GuildUpdated)
            ? await guildService.GetAsync(cancellationToken)
            : null;

        var data = new Dictionary<long, object?>();

        foreach (var item in events)
        {
            Guid id = item.ResourceId ?? Guid.Empty;

            data[item.Sequence] = item.Type switch
            {
                EventTypes.MessageCreated or EventTypes.MessageUpdated or EventTypes.MessageDeleted when messages.TryGetValue(id, out var message) =>
                    message,
                EventTypes.ChannelCreated or EventTypes.ChannelUpdated when channels.TryGetValue(id, out var channel) =>
                    new ChannelEventData(channel.Id, channel.Name, channel.Topic, channel.Type, channel.Position, channel.SlowmodeSeconds),
                EventTypes.RoleCreated or EventTypes.RoleUpdated when roles.TryGetValue(id, out var role) => RoleService.Describe(role),
                EventTypes.MemberJoined or EventTypes.MemberUpdated when members.TryGetValue(id, out var member) => member,
                EventTypes.GuildUpdated => guild,
                _ => null
            };
        }

        return data;
    }

    /// <summary>The frame for <paramref name="item"/>, with data from <see cref="HydrateAsync"/>.</summary>
    public static EventFrames.Event Describe(GuildEvent item, Dictionary<long, object?> data) =>
        new(EventFrames.Version, "event", item.Sequence.ToString(CultureInfo.InvariantCulture), item.Type,
            item.ChannelId, item.ResourceId, item.Revision, data.GetValueOrDefault(item.Sequence));

    /// <summary>
    /// Channel fields shared by every viewer. Effective permissions differ per member, so clients read them
    /// from <c>GET /api/v1/channels</c>, and refresh it after permission events.
    /// </summary>
    public sealed record ChannelEventData(Guid Id, string Name, string? Topic, string Type, int Position, int SlowmodeSeconds);
}
