// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Text.Json;
using Binguschat.Guild.Database;
using Binguschat.Guild.Database.Models;
using Binguschat.Guild.Http;
using Binguschat.Guild.Models;
using Binguschat.Guild.Services.Core;
using Binguschat.Guild.Services.Domain;
using Binguschat.Guild.Services.Presence;
using Binguschat.Guild.Services.Voice;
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
    VoiceEnforcement voice,
    PresenceTracker presence,
    ILogger<EventDispatcher> logger) : BackgroundService
{
    public const int BatchSize = 256;

    // Resuming is for short gaps: it must fit in one connection's outgoing queue.
    public const int MaxReplay = 200;
    public const int MaxReplayBytes = EventConnection.MaxQueuedBytes / 2;

    public static readonly ApiFailure ResyncRequired = new(409, "resync_required",
        "Too much was missed to resume; load a snapshot and reconnect from its cursor");
    public static readonly ApiFailure InvalidCursor = new(400, "invalid_cursor", "The cursor was not issued by this guild");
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
                hub.Delivered();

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
                Valid = member.State == MemberStates.Active && session.SecurityGeneration == member.SecurityGeneration &&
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

    /// <summary>
    /// Prepares a connection that resumes after <paramref name="after"/>: the missed events it may see,
    /// rebuilt from current state and permissions. Fails with <c>resync_required</c> when those events are
    /// no longer retained or exceed <see cref="MaxReplay"/> or <see cref="MaxReplayBytes"/>. Call while holding <see cref="EventHub.Delivery"/>,
    /// and register the connection before releasing it, so no event falls between replay and live delivery.
    /// </summary>
    public async Task<(ResumePlan? Plan, ApiFailure? Failure)> PlanAsync(Guid memberId, long? after, CancellationToken cancellationToken)
    {
        long delivered = Cursor;

        if (after is not { } start)
        {
            return (new ResumePlan(delivered, false, []), null);
        }

        await using var scope = scopes.CreateAsyncScope();
        var db = scope.ServiceProvider.GetRequiredService<GuildDbContext>();
        long head = await db.EventHeads.Select(item => item.LastSequence).SingleAsync(cancellationToken);

        if (start < 0 || start > head)
        {
            return (null, InvalidCursor);
        }

        // A snapshot can be slightly ahead of delivery; live delivery then skips what it already covers.
        if (start >= delivered)
        {
            return (new ResumePlan(start, true, []), null);
        }

        long? oldest = await db.GuildEvents.MinAsync(item => (long?)item.Sequence, cancellationToken);

        if (oldest is null || oldest > start + 1)
        {
            return (null, ResyncRequired);
        }

        var events = await db.GuildEvents.Where(item => item.Sequence > start && item.Sequence <= delivered)
            .OrderBy(item => item.Sequence).Take(MaxReplay + 1).ToListAsync(cancellationToken);

        if (events.Count > MaxReplay)
        {
            return (null, ResyncRequired);
        }

        var data = await scope.ServiceProvider.GetRequiredService<EventHydrator>().HydrateAsync(events, cancellationToken);
        var frames = new List<byte[]>();
        long bytes = 0;

        foreach (var item in events)
        {
            if (!await CanReceiveAsync(scope.ServiceProvider, memberId, item, cancellationToken))
            {
                continue;
            }

            var frame = Frame(item, data);
            bytes += frame.Length;

            if (bytes > MaxReplayBytes)
            {
                return (null, ResyncRequired);
            }

            frames.Add(frame);
        }

        return (new ResumePlan(start, true, frames), null);
    }

    private async Task DeliverAsync(IServiceProvider services, List<GuildEvent> events, CancellationToken cancellationToken)
    {
        var db = services.GetRequiredService<GuildDbContext>();

        // Permission-affecting events invalidate cached visibility; delivery then uses current permissions.
        foreach (var item in events)
        {
            if (item.Type.StartsWith("role.", StringComparison.Ordinal) || item.Type is EventTypes.GuildUpdated or EventTypes.ChannelCreated or
                EventTypes.ChannelDeleted or EventTypes.ChannelPermissionsUpdated)
            {
                visible.Clear();
            }
            else if (item.Type.StartsWith("member.", StringComparison.Ordinal) && item.MemberId is { } memberId)
            {
                visible.Remove(memberId);
            }
        }

        RecheckVoice(events);

        var data = await services.GetRequiredService<EventHydrator>().HydrateAsync(events, cancellationToken);
        var connections = hub.Connections;

        if (events.Any(item => item.ChannelId is not null))
        {
            await LoadVisibleAsync(services, connections.Select(connection => connection.MemberId).ToHashSet(), cancellationToken);
        }

        foreach (var item in events)
        {
            var frame = Frame(item, data);

            foreach (var connection in connections)
            {
                // Resumed connections already have everything up to their cursor.
                if (item.Sequence > connection.After && await CanReceiveAsync(services, connection.MemberId, item, cancellationToken))
                {
                    connection.TryEnqueue(frame);
                }
            }

            // Removed members get no further events; their clients learn why from the close code.
            if (item.Type == EventTypes.MemberRemoved && item.MemberId is { } removed)
            {
                hub.CloseMember(removed, EventCloseCodes.Removed, "membership_ended");
                presence.EndMember(removed);
            }
        }
    }

    // Committed changes that could alter what members in voice may do; the checks run in the background.
    private void RecheckVoice(List<GuildEvent> events)
    {
        foreach (var item in events)
        {
            switch (item.Type)
            {
                case EventTypes.ChannelDeleted when item.ChannelId is { } channelId:
                    voice.ChannelDeleted(channelId);
                    voice.RecheckAll();
                    break;

                case EventTypes.RoleUpdated or EventTypes.RoleDeleted or EventTypes.ChannelPermissionsUpdated or EventTypes.GuildUpdated:
                    voice.RecheckAll();
                    break;

                case EventTypes.MemberUpdated or EventTypes.MemberRemoved when item.MemberId is { } memberId:
                    voice.Recheck([memberId]);
                    break;
            }
        }
    }

    private static byte[] Frame(GuildEvent item, Dictionary<long, object?> data) =>
        JsonSerializer.SerializeToUtf8Bytes(EventHydrator.Describe(item, data), Json);

    // Channel content goes only to members who can see the channel now; everything else goes to all members.
    private async Task<bool> CanReceiveAsync(IServiceProvider services, Guid memberId, GuildEvent item, CancellationToken cancellationToken)
    {
        if (item.ChannelId is not { } channelId || item.Type is EventTypes.ChannelDeleted or EventTypes.ChannelPermissionsUpdated)
        {
            return true;
        }

        if (!visible.ContainsKey(memberId))
        {
            await LoadVisibleAsync(services, [memberId], cancellationToken);
        }

        return visible[memberId].Contains(channelId);
    }

    // Keeps entries only for connected members, plus the requested ones.
    private async Task LoadVisibleAsync(IServiceProvider services, HashSet<Guid> memberIds, CancellationToken cancellationToken)
    {
        var connected = hub.Connections.Select(connection => connection.MemberId).ToHashSet();

        foreach (var stale in visible.Keys.Where(id => !connected.Contains(id) && !memberIds.Contains(id)).ToList())
        {
            visible.Remove(stale);
        }

        var missing = memberIds.Where(id => !visible.ContainsKey(id)).ToList();

        if (missing.Count == 0)
        {
            return;
        }

        var loaded = await services.GetRequiredService<ChannelAccess>().VisibleChannelsAsync(missing, cancellationToken);

        foreach (var (memberId, channels) in loaded)
        {
            visible[memberId] = channels;
        }
    }

    private static JsonSerializerOptions CreateJson()
    {
        var options = new JsonSerializerOptions();
        Program.ConfigureJson(options);
        return options;
    }

    /// <summary>Where a new connection starts: its cursor, whether it resumed, and the frames it missed.</summary>
    public sealed record ResumePlan(long Cursor, bool Resumed, IReadOnlyList<byte[]> Frames);
}
