// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Threading.Channels;
using Binguschat.Guild.Configuration;
using Binguschat.Guild.Database;
using Binguschat.Guild.Http;
using Binguschat.Guild.Models;
using Binguschat.Guild.Services.Core;
using Binguschat.Guild.Services.Domain;
using Microsoft.EntityFrameworkCore;

namespace Binguschat.Guild.Services.Voice;

/// <summary>
/// Keeps connected participants within their rights. After a change that could alter them, callers ask for a
/// re-check once it is committed; the work runs in the background, so LiveKit being slow or down never fails the
/// change. Everyone in voice is also re-checked periodically, which ends the voice of members whose sessions
/// expired and repeats what failed. A participant who may no longer connect is disconnected; any other
/// gets the grants a joining member would get now.
/// </summary>
public sealed class VoiceEnforcement(
    IServiceScopeFactory scopes,
    AppConfig config,
    GuildIdentity identity,
    SessionDeadlines deadlines,
    IssuerPolicy policy,
    VoiceStates states,
    VoiceControl control,
    LiveKitRooms rooms,
    ILogger<VoiceEnforcement> logger) : BackgroundService
{
    private static readonly TimeSpan Interval = TimeSpan.FromSeconds(30);

    private readonly Channel<Request> requests = Channel.CreateUnbounded<Request>(new UnboundedChannelOptions { SingleReader = true });

    // Only used by the worker: the grants last applied to each member's participant, so unchanged ones are not
    // sent again, and rooms of deleted channels that could not be closed yet. A new participant, as when the member
    // reconnects with an older token, gets its grants again.
    private readonly Dictionary<Guid, Applied> applied = [];
    private readonly HashSet<Guid> unclosed = [];

    /// <summary>Re-checks these members once the change that may affect them is committed.</summary>
    public void Recheck(IEnumerable<Guid> memberIds) => Enqueue(new Request(memberIds.ToList(), null));

    /// <summary>Re-checks everyone in voice.</summary>
    public void RecheckAll() => Enqueue(new Request(null, null));

    /// <summary>Closes the room of a deleted channel and drops its states.</summary>
    public void ChannelDeleted(Guid channelId) => Enqueue(new Request([], channelId));

    protected override async Task ExecuteAsync(CancellationToken stoppingToken)
    {
        if (!config.Voice.Enabled)
        {
            return;
        }

        while (!stoppingToken.IsCancellationRequested)
        {
            try
            {
                await RunAsync(await NextAsync(stoppingToken), stoppingToken);
            }
            catch (OperationCanceledException) when (stoppingToken.IsCancellationRequested)
            {
                return;
            }
            catch (Exception error)
            {
                logger.LogWarning("Checking voice rights failed ({Type}); retrying at the next check", error.GetType().Name);
            }
        }
    }

    private void Enqueue(Request request)
    {
        if (config.Voice.Enabled)
        {
            requests.Writer.TryWrite(request);
        }
    }

    // Waits for requests, or the interval, and merges what is pending into one pass.
    private async Task<Pass> NextAsync(CancellationToken cancellationToken)
    {
        using var wait = CancellationTokenSource.CreateLinkedTokenSource(cancellationToken);
        wait.CancelAfter(Interval);

        var pass = new Pass();

        try
        {
            await requests.Reader.WaitToReadAsync(wait.Token);
        }
        catch (OperationCanceledException) when (!cancellationToken.IsCancellationRequested)
        {
            pass.Everyone = true;
        }

        while (requests.Reader.TryRead(out var request))
        {
            if (request.DeletedChannel is { } channelId)
            {
                pass.Deleted.Add(channelId);
            }
            else if (request.MemberIds is null)
            {
                pass.Everyone = true;
            }
            else
            {
                pass.Members.UnionWith(request.MemberIds);
            }
        }

        return pass;
    }

    private async Task RunAsync(Pass pass, CancellationToken cancellationToken)
    {
        if (!await CloseRoomsAsync(pass.Deleted, cancellationToken))
        {
            return;
        }

        var current = states.All();
        applied.Keys.Except(current.Select(state => state.MemberId)).ToList().ForEach(id => applied.Remove(id));

        var targets = pass.Everyone ? current : current.Where(state => pass.Members.Contains(state.MemberId)).ToList();

        if (targets.Count == 0)
        {
            return;
        }

        await using var scope = scopes.CreateAsyncScope();
        var access = scope.ServiceProvider.GetRequiredService<ChannelAccess>();
        var standing = await StandingAsync(scope.ServiceProvider, targets.Select(state => state.MemberId).ToList(), cancellationToken);

        foreach (var channel in targets.GroupBy(state => state.ChannelId))
        {
            var members = channel.Select(state => state.MemberId).ToList();
            var permissions = await access.InChannelAsync(members, channel.Key, cancellationToken);

            foreach (var state in channel)
            {
                if (!await EnforceAsync(state, standing.Contains(state.MemberId), permissions.GetValueOrDefault(state.MemberId), cancellationToken))
                {
                    return;
                }
            }
        }
    }

    // False when LiveKit is unreachable, which ends the pass; the next one retries.
    private async Task<bool> EnforceAsync(VoiceState listed, bool inGoodStanding, ChannelPermissions? permissions, CancellationToken cancellationToken)
    {
        // The pass started from a snapshot; a mute or a move since then must not be undone.
        if (states.Get(listed.MemberId) is not { } state || state.ChannelId != listed.ChannelId)
        {
            return true;
        }

        if (!inGoodStanding || permissions is not { ViewChannel: true, Connect: true })
        {
            applied.Remove(state.MemberId);

            var disconnected = await control.DisconnectAsync(state.MemberId, state.ChannelId, cancellationToken);
            return Reached(disconnected.Failure);
        }

        var grants = new Applied(state.Sid, string.Join(',', VoiceGrants.ForParticipant(permissions, state.ServerMute).CanPublishSources));

        if (applied.GetValueOrDefault(state.MemberId) == grants)
        {
            return true;
        }

        var result = await control.ApplyAsync(state.MemberId, state.ChannelId, permissions, state.ServerMute, muteMicrophone: false, cancellationToken);

        if (result.Failure is null)
        {
            applied[state.MemberId] = grants;
        }

        return Reached(result.Failure);
    }

    private bool Reached(ApiFailure? failure)
    {
        if (failure != LiveKitRooms.Unavailable)
        {
            return true;
        }

        logger.LogWarning("Cannot reach the voice server to enforce rights; retrying at the next check");
        return false;
    }

    private async Task<bool> CloseRoomsAsync(IReadOnlyCollection<Guid> deleted, CancellationToken cancellationToken)
    {
        unclosed.UnionWith(deleted);

        foreach (var channelId in unclosed.ToList())
        {
            states.RemoveChannel(channelId);

            if (!Reached((await rooms.DeleteRoomAsync(VoiceRooms.Name(identity.GuildId, channelId), cancellationToken)).Failure))
            {
                return false;
            }

            unclosed.Remove(channelId);
        }

        return true;
    }

    // The members who are active, not banned, and have a session that is still valid.
    private async Task<HashSet<Guid>> StandingAsync(IServiceProvider services, List<Guid> memberIds, CancellationToken cancellationToken)
    {
        var db = services.GetRequiredService<GuildDbContext>();
        var now = DateTimeOffset.UtcNow;

        var sessions = await db.GuildSessions
            .Where(session => memberIds.Contains(session.MemberId) && session.RevokedAt == null && session.IdleExpiresAt > now)
            .Join(db.Members, session => session.MemberId, member => member.Id, (session, member) => new
            {
                session.MemberId,
                session.IdentityVerifiedAt,
                member.Issuer,
                Valid = member.State == MemberStates.Active && session.SecurityGeneration == member.SecurityGeneration &&
                    !db.Bans.Any(ban => ban.MemberId == member.Id)
            })
            .ToListAsync(cancellationToken);

        return sessions
            .Where(session => session.Valid && policy.IsTrusted(session.Issuer) && now < deadlines.HardExpiresAt(session.IdentityVerifiedAt))
            .Select(session => session.MemberId)
            .ToHashSet();
    }

    private sealed record Applied(string? Sid, string Grants);

    private sealed record Request(List<Guid>? MemberIds, Guid? DeletedChannel);

    private sealed class Pass
    {
        public bool Everyone { get; set; }
        public HashSet<Guid> Members { get; } = [];
        public HashSet<Guid> Deleted { get; } = [];
    }
}
