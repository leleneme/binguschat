// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Data;
using Binguschat.Guild.Database;
using Binguschat.Guild.Database.Models;
using Binguschat.Guild.Http;
using Binguschat.Guild.Models;
using Microsoft.EntityFrameworkCore;

namespace Binguschat.Guild.Services.Domain;

/// <summary>
/// Shared rules for administrative changes. Every change runs in a serializable transaction that first
/// locks the guild row, then reads the actor's permissions, so a check cannot pass on permissions that a
/// concurrent change has already revoked.
/// </summary>
public sealed class GuildAdministration(GuildDbContext db)
{
    public static readonly ApiFailure MissingPermission = new(403, "missing_permission", "You do not have permission to do that");
    public static readonly ApiFailure InsufficientRank = new(403, "insufficient_rank", "Your highest role must be above the target's");
    public static readonly ApiFailure CannotGrant = new(403, "cannot_grant_permission", "You cannot grant permissions you do not have");
    public static readonly ApiFailure MemberNotFound = new(404, "member_not_found", "Member not found");

    public async Task<Outcome<T>> RunAsync<T>(
        Guid actorId, Func<Actor, DateTimeOffset, Task<Outcome<T>>> action, CancellationToken cancellationToken)
    {
        try
        {
            await using var transaction = await db.Database.BeginTransactionAsync(IsolationLevel.Serializable, cancellationToken);

            await db.GuildSettings.Where(guild => guild.Id == 1).ExecuteUpdateAsync(
                setters => setters.SetProperty(guild => guild.Version, Guid.NewGuid()), cancellationToken);

            if (await LoadActorAsync(actorId, cancellationToken) is not { } actor)
            {
                return Outcome<T>.Fail(GuildSessionService.InvalidSession);
            }

            var result = await action(actor, DateTimeOffset.UtcNow);

            if (result.Failure is null)
            {
                await db.SaveChangesAsync(cancellationToken);
                await transaction.CommitAsync(cancellationToken);
            }

            return result;
        }
        catch (Exception error) when (DatabaseFailures.IsConcurrency(error))
        {
            return Outcome<T>.Fail(GuildSessionService.Busy);
        }
    }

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

    /// <summary>Ends a membership: revokes sessions and removes roles. Identity and generation are kept.</summary>
    public async Task RemoveMembershipAsync(Guid memberId, DateTimeOffset now, CancellationToken cancellationToken)
    {
        await db.GuildSessions.Where(session => session.MemberId == memberId && session.RevokedAt == null)
            .ExecuteUpdateAsync(setters => setters.SetProperty(session => session.RevokedAt, now), cancellationToken);

        await db.MemberRoles.Where(item => item.MemberId == memberId).ExecuteDeleteAsync(cancellationToken);

        await db.Members.Where(member => member.Id == memberId).ExecuteUpdateAsync(setters => setters
            .SetProperty(member => member.State, "left")
            .SetProperty(member => member.Version, Guid.NewGuid()), cancellationToken);
    }

    public void Audit(Guid? actorId, string action, DateTimeOffset now, Guid? targetMemberId = null, Guid? targetRoleId = null) =>
        db.AuditEntries.Add(new AuditEntry
        {
            ActorMemberId = actorId,
            Action = action,
            TargetMemberId = targetMemberId,
            TargetRoleId = targetRoleId,
            CreatedAt = now
        });

    // The everyone role (position 0) applies to every member, plus any roles assigned to them.
    private IQueryable<Role> RolesOf(Guid memberId) => db.Roles.Where(role =>
        role.Position == 0 || db.MemberRoles.Any(item => item.MemberId == memberId && item.RoleId == role.Id));
}
