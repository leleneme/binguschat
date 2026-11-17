// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Globalization;
using System.Text.Json;
using Binguschat.Guild.Database;
using Binguschat.Guild.Database.Models;
using Binguschat.Guild.Services.Core;
using Binguschat.Guild.Services.Domain;
using Microsoft.EntityFrameworkCore;

namespace Binguschat.Guild.Services.Events;

/// <summary>
/// Reads committed events from PostgreSQL in sequence order and delivers them to open connections.
/// The database is the source of truth: the signal only shortens the wait, and every batch is rebuilt
/// from current state and current permissions. Also closes connections whose sessions became invalid.
/// </summary>
public sealed class EventDispatcher(
    IServiceScopeFactory scopes,
    EventHub hub,
    EventSignal signal,
    IssuerPolicy policy,
    SessionDeadlines deadlines,
    ILogger<EventDispatcher> logger) : BackgroundService
{
    public const int BatchSize = 256;
    private static readonly TimeSpan PollInterval = TimeSpan.FromSeconds(1);
    private static readonly TimeSpan SweepInterval = TimeSpan.FromSeconds(30);

    public static readonly JsonSerializerOptions Json = CreateJson();

    // Channels each connected member can see; only used while holding hub.Delivery.
    private readonly Dictionary<Guid, HashSet<Guid>> visible = [];
    private long cursor = -1;
    private DateTimeOffset lastSweep = DateTimeOffset.UtcNow;

    /// <summary>The last delivered sequence. Read it while holding <see cref="EventHub.Delivery"/>.</summary>
    public long Cursor => Volatile.Read(ref cursor);

    public override async Task StartAsync(CancellationToken cancellationToken)
    {
        // Live delivery starts at the current head; earlier events are history, not live traffic.
        await using var scope = scopes.CreateAsyncScope();
        var db = scope.ServiceProvider.GetRequiredService<GuildDbContext>();
        Volatile.Write(ref cursor, await db.EventHeads.Select(head => head.LastSequence).SingleAsync(cancellationToken));

        await base.StartAsync(cancellationToken);
    }

    public override async Task StopAsync(CancellationToken cancellationToken)
    {
        hub.CloseAll(1001, "shutting_down");
        await base.StopAsync(cancellationToken);
    }

    protected override async Task ExecuteAsync(CancellationToken stoppingToken)
    {
        while (!stoppingToken.IsCancellationRequested)
        {
            try
            {
                await signal.WaitAsync(PollInterval, stoppingToken);
                await DispatchPendingAsync(stoppingToken);

                if (DateTimeOffset.UtcNow - lastSweep >= SweepInterval)
                {
                    await SweepAsync(stoppingToken);
                }
            }
            catch (OperationCanceledException) when (stoppingToken.IsCancellationRequested)
            {
                return;
            }
            catch (Exception error)
            {
                logger.LogWarning("Event dispatch failed ({Type}); retrying", error.GetType().Name);
                await Task.Delay(PollInterval, stoppingToken);
            }
        }
    }

    /// <summary>Delivers every committed event after the cursor, in batches.</summary>
    public async Task DispatchPendingAsync(CancellationToken cancellationToken)
    {
        while (true)
        {
            await hub.Delivery.WaitAsync(cancellationToken);

            try
            {
                await using var scope = scopes.CreateAsyncScope();
                var db = scope.ServiceProvider.GetRequiredService<GuildDbContext>();
                long after = Cursor;

                var events = await db.GuildEvents.Where(item => item.Sequence > after)
                    .OrderBy(item => item.Sequence).Take(BatchSize).ToListAsync(cancellationToken);

                if (events.Count == 0)
                {
                    return;
                }

                await DeliverAsync(scope.ServiceProvider, events, cancellationToken);
                Volatile.Write(ref cursor, events[^1].Sequence);

                if (events.Count < BatchSize)
                {
                    return;
                }
            }
            finally
            {
                hub.Delivery.Release();
            }
        }
    }

    /// <summary>Closes connections whose session was revoked, expired, or lost its member, ban or issuer standing.</summary>
    public async Task SweepAsync(CancellationToken cancellationToken)
    {
        lastSweep = DateTimeOffset.UtcNow;
        var connections = hub.Connections;

        if (connections.Count == 0)
        {
            return;
        }

        await using var scope = scopes.CreateAsyncScope();
        var db = scope.ServiceProvider.GetRequiredService<GuildDbContext>();
        var ids = connections.Select(connection => connection.SessionId).ToList();
        var now = DateTimeOffset.UtcNow;

        var sessions = await db.GuildSessions
            .Where(session => ids.Contains(session.Id) && session.RevokedAt == null && session.IdleExpiresAt > now)
            .Join(db.Members, session => session.MemberId, member => member.Id, (session, member) => new
            {
                session.Id,
                session.IdentityVerifiedAt,
                Valid = member.State == "active" && session.SecurityGeneration == member.SecurityGeneration &&
                    !db.Bans.Any(ban => ban.MemberId == member.Id),
                member.Issuer
            })
            .ToDictionaryAsync(session => session.Id, cancellationToken);

        foreach (var connection in connections)
        {
            if (!sessions.TryGetValue(connection.SessionId, out var session) || !session.Valid || !policy.IsTrusted(session.Issuer))
            {
                connection.Close(EventCloseCodes.InvalidSession, "invalid_session");
            }
            else if (now >= deadlines.HardExpiresAt(session.IdentityVerifiedAt))
            {
                connection.Close(EventCloseCodes.RevalidationRequired, "identity_revalidation_required");
            }
        }
    }

    private async Task DeliverAsync(IServiceProvider services, List<GuildEvent> events, CancellationToken cancellationToken)
    {
        var db = services.GetRequiredService<GuildDbContext>();

        // Permission-affecting events invalidate cached visibility; delivery then uses current permissions.
        foreach (var item in events)
        {
            if (item.Type.StartsWith("role.", StringComparison.Ordinal) || item.Type is "guild.updated" or "channel.created" or
                "channel.deleted" or "channel.permissions_updated")
            {
                visible.Clear();
            }
            else if (item.Type.StartsWith("member.", StringComparison.Ordinal) && item.MemberId is { } memberId)
            {
                visible.Remove(memberId);
            }
        }

        var data = await HydrateAsync(services, db, events, cancellationToken);
        var connections = hub.Connections;

        foreach (var item in events)
        {
            var frame = JsonSerializer.SerializeToUtf8Bytes(new EventFrames.Event(
                EventFrames.Version, "event", item.Sequence.ToString(CultureInfo.InvariantCulture), item.Type,
                item.ChannelId, item.ResourceId, item.Revision, data.GetValueOrDefault(item.Sequence)), Json);

            foreach (var connection in connections)
            {
                if (await CanReceiveAsync(services, connection.MemberId, item, cancellationToken))
                {
                    connection.TryEnqueue(frame);
                }
            }

            // Removed members get no further events; their clients learn why from the close code.
            if (item.Type == "member.removed" && item.MemberId is { } removed)
            {
                hub.CloseMember(removed, EventCloseCodes.Removed, "membership_ended");
            }
        }
    }

    // Channel content goes only to members who can see the channel now; everything else goes to all members.
    private async Task<bool> CanReceiveAsync(IServiceProvider services, Guid memberId, GuildEvent item, CancellationToken cancellationToken)
    {
        if (item.ChannelId is not { } channelId || item.Type is "channel.deleted" or "channel.permissions_updated")
        {
            return true;
        }

        if (!visible.TryGetValue(memberId, out var channels))
        {
            var administration = services.GetRequiredService<GuildAdministration>();
            var access = services.GetRequiredService<ChannelAccess>();
            var rank = await administration.RankOfAsync(memberId, cancellationToken);
            var permissions = await access.ForMemberAsync(memberId, rank, cancellationToken);

            channels = permissions.Where(entry => entry.Value.ViewChannel).Select(entry => entry.Key).ToHashSet();
            visible[memberId] = channels;
        }

        return channels.Contains(channelId);
    }

    // Builds each event's data from current state, so deleted or changed content is never replayed.
    private static async Task<Dictionary<long, object?>> HydrateAsync(
        IServiceProvider services, GuildDbContext db, List<GuildEvent> events, CancellationToken cancellationToken)
    {
        List<Guid> Ids(Func<GuildEvent, bool> select) =>
            events.Where(select).Select(item => item.ResourceId).OfType<Guid>().Distinct().ToList();

        var messageIds = Ids(item => item.Type.StartsWith("message.", StringComparison.Ordinal));
        var channelIds = Ids(item => item.Type is "channel.created" or "channel.updated");
        var roleIds = Ids(item => item.Type is "role.created" or "role.updated");
        var memberIds = Ids(item => item.Type is "member.joined" or "member.updated");

        var messageRows = await db.Messages.Where(item => messageIds.Contains(item.Id)).ToListAsync(cancellationToken);
        var messages = (await services.GetRequiredService<MessageService>().DescribeAsync(messageRows, cancellationToken))
            .ToDictionary(item => item.Id);
        var channels = await db.Channels.Where(item => channelIds.Contains(item.Id) && item.DeletedAt == null)
            .ToDictionaryAsync(item => item.Id, cancellationToken);
        var roles = await db.Roles.Where(item => roleIds.Contains(item.Id)).ToDictionaryAsync(item => item.Id, cancellationToken);

        var members = memberIds.Count == 0 ? [] : (await services.GetRequiredService<MemberService>()
            .DescribeAsync(await db.Members.Where(item => memberIds.Contains(item.Id) && item.State == "active").ToListAsync(cancellationToken),
                cancellationToken)).ToDictionary(item => item.Id);

        var guild = events.Any(item => item.Type == "guild.updated")
            ? await services.GetRequiredService<GuildService>().GetAsync(cancellationToken)
            : null;

        var data = new Dictionary<long, object?>();

        foreach (var item in events)
        {
            Guid id = item.ResourceId ?? Guid.Empty;

            data[item.Sequence] = item.Type switch
            {
                "message.created" or "message.updated" or "message.deleted" when messages.TryGetValue(id, out var message) =>
                    message,
                "channel.created" or "channel.updated" when channels.TryGetValue(id, out var channel) =>
                    new ChannelEventData(channel.Id, channel.Name, channel.Topic, channel.Position, channel.SlowmodeSeconds),
                "role.created" or "role.updated" when roles.TryGetValue(id, out var role) => RoleService.Describe(role),
                "member.joined" or "member.updated" when members.TryGetValue(id, out var member) => member,
                "guild.updated" => guild,
                _ => null
            };
        }

        return data;
    }

    private static JsonSerializerOptions CreateJson()
    {
        var options = new JsonSerializerOptions();
        Program.ConfigureJson(options);
        return options;
    }

    /// <summary>
    /// Channel fields shared by every viewer. Effective permissions differ per member, so clients read them
    /// from <c>GET /api/v1/channels</c>, and refresh it after permission events.
    /// </summary>
    public sealed record ChannelEventData(Guid Id, string Name, string? Topic, int Position, int SlowmodeSeconds);
}
