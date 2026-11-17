// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Guild.Database;
using Binguschat.Guild.Database.Models;
using Binguschat.Guild.Http;
using Binguschat.Guild.Models;
using Binguschat.Guild.Services.Events;
using Microsoft.EntityFrameworkCore;

namespace Binguschat.Guild.Services.Domain;

/// <summary>
/// Shared rules for administrative changes. Every change runs through <see cref="EventLog.RunAsync"/>,
/// which serializes writes, and reads the actor's permissions after that, so a check cannot pass on
/// permissions that a concurrent change has already revoked.
/// </summary>
public sealed class GuildAdministration(GuildDbContext db, EventLog events)
{
    public static readonly ApiFailure MissingPermission = new(403, "missing_permission", "You do not have permission to do that");
    public static readonly ApiFailure InsufficientRank = new(403, "insufficient_rank", "Your highest role must be above the target's");
    public static readonly ApiFailure CannotGrant = new(403, "cannot_grant_permission", "You cannot grant permissions you do not have");
    public static readonly ApiFailure MemberNotFound = new(404, "member_not_found", "Member not found");

    public Task<Outcome<T>> RunAsync<T>(
        Guid actorId, Func<Actor, DateTimeOffset, Task<Outcome<T>>> action, CancellationToken cancellationToken) =>
        events.RunAsync<T>(async now =>
        {
            // Read after the event-head lock, so the actor's permissions reflect every earlier commit.
            if (await LoadActorAsync(actorId, cancellationToken) is not { } actor)
            {
                return Outcome<T>.Fail(GuildSessionService.InvalidSession);
            }

            return await action(actor, now);
        }, cancellationToken);

    /// <summary>Loads an active member's rank and combined permissions; null if they are not an active member.</summary>
    public async Task<Actor?> LoadActorAsync(Guid memberId, CancellationToken cancellationToken)
    {
        if (!await db.Members.AnyAsync(member => member.Id == memberId && member.State == "active", cancellationToken))
        {
            return null;
        }

        var rank = await RankOfAsync(memberId, cancellationToken);
        var roles = await RolesOf(memberId).ToListAsync(cancellationToken);

        // Grants combine by union; the owner has every permission regardless of roles.
        var permissions = rank.IsOwner
            ? PermissionSet.All
            : roles.Aggregate(PermissionSet.None, (combined, role) => combined.Union(PermissionSet.Of(role)));

        return new Actor(memberId, rank, permissions);
    }

    public async Task<Rank> RankOfAsync(Guid memberId, CancellationToken cancellationToken)
    {
        var ownerId = await db.GuildSettings.Select(guild => guild.OwnerMemberId).SingleAsync(cancellationToken);
        int top = await RolesOf(memberId).MaxAsync(role => role.Position, cancellationToken);

        return new Rank(ownerId == memberId, top);
    }

    /// <summary>Appends a durable event to the current write; see <see cref="EventLog.AppendAsync"/>.</summary>
    public Task<long> EmitAsync(string type, DateTimeOffset now, CancellationToken cancellationToken,
        Guid? channelId = null, Guid? memberId = null, Guid? resourceId = null, int? revision = null) =>
        events.AppendAsync(type, now, cancellationToken, channelId, memberId, resourceId, revision);

    /// <summary>
    /// Ends a membership: revokes sessions and removes roles. Identity and generation are kept.
    /// Emits <c>member.removed</c> if the member was active.
    /// </summary>
    public async Task RemoveMembershipAsync(Guid memberId, DateTimeOffset now, CancellationToken cancellationToken)
    {
        if (await db.Members.AnyAsync(member => member.Id == memberId && member.State == "active", cancellationToken))
        {
            await events.AppendAsync("member.removed", now, cancellationToken, memberId: memberId, resourceId: memberId);
        }

        await db.GuildSessions.Where(session => session.MemberId == memberId && session.RevokedAt == null)
            .ExecuteUpdateAsync(setters => setters.SetProperty(session => session.RevokedAt, now), cancellationToken);

        await db.MemberRoles.Where(item => item.MemberId == memberId).ExecuteDeleteAsync(cancellationToken);

        await db.Members.Where(member => member.Id == memberId).ExecuteUpdateAsync(setters => setters
            .SetProperty(member => member.State, "left")
            .SetProperty(member => member.Version, Guid.NewGuid()), cancellationToken);
    }

    public void Audit(Guid? actorId, string action, DateTimeOffset now,
        Guid? targetMemberId = null, Guid? targetRoleId = null, Guid? targetChannelId = null) =>
        db.AuditEntries.Add(new AuditEntry
        {
            ActorMemberId = actorId,
            Action = action,
            TargetMemberId = targetMemberId,
            TargetRoleId = targetRoleId,
            TargetChannelId = targetChannelId,
            CreatedAt = now
        });

    public Task<List<Role>> RolesOfAsync(Guid memberId, CancellationToken cancellationToken) =>
        RolesOf(memberId).ToListAsync(cancellationToken);

    // The everyone role (position 0) applies to every member, plus any roles assigned to them.
    private IQueryable<Role> RolesOf(Guid memberId) => db.Roles.Where(role =>
        role.Position == 0 || db.MemberRoles.Any(item => item.MemberId == memberId && item.RoleId == role.Id));
}
