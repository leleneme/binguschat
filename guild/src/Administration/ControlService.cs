// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Guild.Configuration;
using Binguschat.Guild.Database;
using Binguschat.Guild.Database.Models;
using Binguschat.Guild.Http;
using Binguschat.Guild.Models;
using Binguschat.Guild.Models.Responses;
using Binguschat.Guild.Services.Core;
using Binguschat.Guild.Services.Domain;
using Binguschat.Guild.Services.Events;
using Binguschat.Guild.Services.Presence;
using Binguschat.Guild.Services.Voice;
using Microsoft.EntityFrameworkCore;

namespace Binguschat.Guild.Administration;

/// <summary>Operator actions over the private control channel. Every change is recorded in the audit log.</summary>
public sealed class ControlService(
    GuildDbContext db,
    AppConfig config,
    IssuerPolicy policy,
    EventLog events,
    EventHub hub,
    EventDispatcher dispatcher,
    VoiceEnforcement voice,
    PresenceTracker presence,
    GuildIdentity identity,
    ILogger<ControlService> logger)
{
    public static readonly ApiFailure ChannelNotDeleted = new(404, "deleted_channel_not_found", "No deleted channel has that ID");

    /// <summary>Emergency revocation: one member's sessions, or everyone's. Open sockets close at once.</summary>
    public async Task<Outcome<RevokedSessionsResponse>> RevokeSessionsAsync(Guid? memberId, CancellationToken cancellationToken)
    {
        var now = DateTimeOffset.UtcNow;

        if (memberId is { } target && !await db.Members.AnyAsync(member => member.Id == target, cancellationToken))
        {
            return Outcome<RevokedSessionsResponse>.Fail(GuildAdministration.MemberNotFound);
        }
        var sessions = db.GuildSessions.Where(session => session.RevokedAt == null && (memberId == null || session.MemberId == memberId));
        var ids = await sessions.Select(session => session.Id).ToListAsync(cancellationToken);

        int revoked = await sessions.ExecuteUpdateAsync(setters => setters.SetProperty(session => session.RevokedAt, now), cancellationToken);

        db.AuditEntries.Add(new AuditEntry { Action = memberId is null ? "ctl.sessions.revoke_all" : "ctl.sessions.revoke", TargetMemberId = memberId, CreatedAt = now });
        await db.SaveChangesAsync(cancellationToken);

        foreach (var id in ids)
        {
            hub.CloseSession(id, EventCloseCodes.InvalidSession, "invalid_session");
            presence.EndSession(id);
        }

        voice.RecheckAll();

        logger.LogInformation("Local operator revoked {Count} sessions ({Scope})", revoked, memberId is null ? "all" : "one member");
        return Outcome<RevokedSessionsResponse>.Success(new RevokedSessionsResponse(revoked));
    }

    public async Task<ApiFailure?> SetMembershipAsync(string mode, CancellationToken cancellationToken)
    {
        long sequence = 0;

        var result = await events.RunAsync(async now =>
        {
            var current = await db.GuildSettings.Select(guild => guild.MembershipMode).SingleAsync(cancellationToken);

            if (current == mode)
            {
                return Outcome<bool>.Success(false);
            }

            await db.GuildSettings.Where(item => item.Id == 1).ExecuteUpdateAsync(setters => setters
                .SetProperty(item => item.MembershipMode, mode)
                .SetProperty(item => item.UpdatedAt, now), cancellationToken);

            db.AuditEntries.Add(new AuditEntry { Action = "ctl.membership.set", CreatedAt = now });
            sequence = await events.AppendAsync(EventTypes.GuildUpdated, now, cancellationToken);
            return Outcome<bool>.Success(true);
        }, cancellationToken);

        // Discovery publishes the membership mode from memory; update it only once the change committed.
        if (result.Value)
        {
            identity.SetMembershipMode(mode, sequence);
            logger.LogInformation("Local operator set membership to {Mode}", mode);
        }

        return result.Failure;
    }

    public Task<List<DeletedChannelResponse>> DeletedChannelsAsync(CancellationToken cancellationToken) =>
        db.Channels.Where(channel => channel.DeletedAt != null)
            .OrderBy(channel => channel.DeletedAt)
            .Select(channel => new DeletedChannelResponse(channel.Id, channel.Name, channel.DeletedAt!.Value, channel.PurgeRequestedAt,
                db.Messages.Count(message => message.ChannelId == channel.Id)))
            .ToListAsync(cancellationToken);

    /// <summary>Schedules a deleted channel's content for permanent removal by the retention worker.</summary>
    public async Task<ApiFailure?> RequestPurgeAsync(Guid channelId, CancellationToken cancellationToken)
    {
        var now = DateTimeOffset.UtcNow;

        int marked = await db.Channels.Where(channel => channel.Id == channelId && channel.DeletedAt != null)
            .ExecuteUpdateAsync(setters => setters.SetProperty(channel => channel.PurgeRequestedAt, now), cancellationToken);

        if (marked == 0)
        {
            return ChannelNotDeleted;
        }

        db.AuditEntries.Add(new AuditEntry { Action = "ctl.channel.purge", CreatedAt = now, TargetChannelId = channelId });
        await db.SaveChangesAsync(cancellationToken);

        logger.LogInformation("Local operator requested a purge of deleted channel {ChannelId}", channelId);
        return null;
    }

    public async Task<IssuerPolicyResponse> IssuersAsync(CancellationToken cancellationToken)
    {
        var options = config.Issuers;
        var counts = await db.Members.Where(member => member.State == MemberStates.Active)
            .GroupBy(member => member.Issuer)
            .Select(group => new { Issuer = group.Key, Count = group.Count() })
            .OrderBy(item => item.Issuer)
            .ToListAsync(cancellationToken);

        return new IssuerPolicyResponse(options.Mode, options.Allowed, options.Blocked, options.PrivateOrigins, options.PrivateNetworks,
            options.Pinned.Select(pin => new PinnedIssuerResponse(pin.Origin, pin.Keys)).ToList(),
            counts.Select(item => new IssuerMembersResponse(item.Issuer, policy.IsTrusted(item.Issuer), item.Count)).ToList());
    }

    public async Task<DiagnosticsResponse> DiagnosticsAsync(CancellationToken cancellationToken)
    {
        var now = DateTimeOffset.UtcNow;
        var live = db.Attachments.Where(item => item.DeletedAt == null);

        return new DiagnosticsResponse(
            await db.Members.CountAsync(member => member.State == MemberStates.Active, cancellationToken),
            await db.GuildSessions.CountAsync(session => session.RevokedAt == null && session.IdleExpiresAt > now, cancellationToken),
            hub.Connections.Count,
            await db.EventHeads.Select(head => head.LastSequence).SingleAsync(cancellationToken),
            dispatcher.Cursor,
            await db.GuildEvents.CountAsync(cancellationToken),
            await db.Channels.CountAsync(channel => channel.DeletedAt == null, cancellationToken),
            await db.Channels.CountAsync(channel => channel.DeletedAt != null, cancellationToken),
            await db.Messages.CountAsync(cancellationToken),
            await live.CountAsync(cancellationToken),
            await StoredBytesAsync(live, cancellationToken),
            await live.CountAsync(item => item.MessageId == null, cancellationToken));
    }

    // Attachments with the same content share a file.
    private static async Task<long> StoredBytesAsync(IQueryable<Attachment> attachments, CancellationToken cancellationToken)
    {
        long shared = await attachments.Where(item => item.Hash != null)
            .Select(item => new { item.Hash, item.Size }).Distinct()
            .SumAsync(item => (long?)item.Size, cancellationToken) ?? 0;

        long single = await attachments.Where(item => item.Hash == null)
            .SumAsync(item => (long?)item.Size, cancellationToken) ?? 0;

        return shared + single;
    }
}
