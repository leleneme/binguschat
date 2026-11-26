// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Guild.Database;
using Binguschat.Guild.Database.Models;
using Binguschat.Guild.Http;
using Binguschat.Guild.Models;
using Binguschat.Guild.Models.Responses;
using Microsoft.EntityFrameworkCore;

namespace Binguschat.Guild.Services.Domain;

public sealed class MemberService(GuildDbContext db, GuildAdministration administration)
{
    public const int MaxPageSize = 200;

    public static readonly ApiFailure OwnerCannotLeave = new(409, "owner_cannot_leave", "Transfer ownership before leaving the guild");
    public static readonly ApiFailure InvalidRoles = new(422, "invalid_roles", "Roles must exist and cannot include the everyone role");

    /// <summary>Active members ordered by ID; pass the last ID seen as <paramref name="after"/> for the next page.</summary>
    public async Task<IReadOnlyList<MemberResponse>> ListAsync(Guid? after, int limit, CancellationToken cancellationToken)
    {
        var members = await db.Members
            .Where(member => member.State == MemberStates.Active && (after == null || member.Id.CompareTo(after.Value) > 0))
            .OrderBy(member => member.Id)
            .Take(Math.Clamp(limit, 1, MaxPageSize))
            .ToListAsync(cancellationToken);

        return await DescribeAsync(members, cancellationToken);
    }

    public async Task<MemberResponse?> GetAsync(Guid memberId, CancellationToken cancellationToken)
    {
        var member = await db.Members.SingleOrDefaultAsync(item => item.Id == memberId && item.State == MemberStates.Active, cancellationToken);
        return member is null ? null : (await DescribeAsync([member], cancellationToken))[0];
    }

    public async Task<SelfResponse?> GetSelfAsync(Guid memberId, CancellationToken cancellationToken)
    {
        var actor = await administration.LoadActorAsync(memberId, cancellationToken);
        var member = await GetAsync(memberId, cancellationToken);

        return actor is null || member is null ? null : new SelfResponse(member, actor.Permissions, actor.Rank.TopPosition);
    }

    public Task<Outcome<bool>> LeaveAsync(Guid actorId, CancellationToken cancellationToken) =>
        administration.RunAsync<bool>(actorId, async (actor, now) =>
        {
            if (actor.Rank.IsOwner)
            {
                return Outcome<bool>.Fail(OwnerCannotLeave);
            }

            await administration.RemoveMembershipAsync(actor.MemberId, now, cancellationToken);
            administration.Audit(actor.MemberId, "member.leave", now, targetMemberId: actor.MemberId);

            return Outcome<bool>.Success(true);
        }, cancellationToken);

    public Task<Outcome<bool>> KickAsync(Guid actorId, Guid targetId, CancellationToken cancellationToken) =>
        administration.RunAsync<bool>(actorId, async (actor, now) =>
        {
            if (!actor.Permissions.KickMembers)
            {
                return Outcome<bool>.Fail(GuildAdministration.MissingPermission);
            }

            if (!await db.Members.AnyAsync(member => member.Id == targetId && member.State == MemberStates.Active, cancellationToken))
            {
                return Outcome<bool>.Fail(GuildAdministration.MemberNotFound);
            }

            if (!actor.Rank.Outranks(await administration.RankOfAsync(targetId, cancellationToken)))
            {
                return Outcome<bool>.Fail(GuildAdministration.InsufficientRank);
            }

            await administration.RemoveMembershipAsync(targetId, now, cancellationToken);
            administration.Audit(actor.MemberId, "member.kick", now, targetMemberId: targetId);

            return Outcome<bool>.Success(true);
        }, cancellationToken);

    /// <summary>
    /// Replaces a member's roles. Every role added or removed must be below the actor's highest role, and
    /// changing another member's roles needs a higher rank than theirs. Members may change their own lower roles.
    /// </summary>
    public Task<Outcome<MemberResponse>> SetRolesAsync(
        Guid actorId, Guid targetId, IReadOnlyList<Guid> roleIds, CancellationToken cancellationToken) =>
        administration.RunAsync<MemberResponse>(actorId, async (actor, now) =>
        {
            if (!actor.Permissions.ManageRoles)
            {
                return Outcome<MemberResponse>.Fail(GuildAdministration.MissingPermission);
            }

            var member = await db.Members.SingleOrDefaultAsync(item => item.Id == targetId && item.State == MemberStates.Active, cancellationToken);

            if (member is null)
            {
                return Outcome<MemberResponse>.Fail(GuildAdministration.MemberNotFound);
            }

            if (targetId != actor.MemberId && !actor.Rank.Outranks(await administration.RankOfAsync(targetId, cancellationToken)))
            {
                return Outcome<MemberResponse>.Fail(GuildAdministration.InsufficientRank);
            }

            var requested = await db.Roles.Where(role => roleIds.Contains(role.Id)).ToListAsync(cancellationToken);

            if (requested.Count != roleIds.Count || requested.Any(role => role.Position == 0))
            {
                return Outcome<MemberResponse>.Fail(InvalidRoles);
            }

            var current = await db.Roles
                .Where(role => db.MemberRoles.Any(item => item.MemberId == targetId && item.RoleId == role.Id))
                .ToListAsync(cancellationToken);

            var added = requested.ExceptBy(current.Select(role => role.Id), role => role.Id).ToList();
            var removed = current.ExceptBy(requested.Select(role => role.Id), role => role.Id).ToList();

            if (added.Concat(removed).Any(role => !actor.Rank.CanManageRole(role.Position)))
            {
                return Outcome<MemberResponse>.Fail(GuildAdministration.InsufficientRank);
            }

            if (added.Any(role => !actor.Permissions.CanGrant(PermissionSet.None, PermissionSet.Of(role))))
            {
                return Outcome<MemberResponse>.Fail(GuildAdministration.MissingPermission);
            }

            var removedIds = removed.Select(role => role.Id).ToList();
            await db.MemberRoles.Where(item => item.MemberId == targetId && removedIds.Contains(item.RoleId))
                .ExecuteDeleteAsync(cancellationToken);

            db.MemberRoles.AddRange(added.Select(role => new MemberRole { MemberId = targetId, RoleId = role.Id }));

            if (added.Count + removed.Count > 0)
            {
                administration.Audit(actor.MemberId, "member.roles", now, targetMemberId: targetId);
                await administration.EmitAsync(EventTypes.MemberUpdated, now, cancellationToken, memberId: targetId, resourceId: targetId);
            }

            await db.SaveChangesAsync(cancellationToken);
            return Outcome<MemberResponse>.Success((await DescribeAsync([member], cancellationToken))[0]);
        }, cancellationToken);

    public async Task<IReadOnlyList<MemberResponse>> DescribeAsync(IReadOnlyList<Member> members, CancellationToken cancellationToken)
    {
        var ids = members.Select(member => member.Id).ToList();
        var ownerId = await db.GuildSettings.Select(guild => guild.OwnerMemberId).SingleAsync(cancellationToken);

        var assignments = await db.MemberRoles.Where(item => ids.Contains(item.MemberId))
            .Join(db.Roles, item => item.RoleId, role => role.Id, (item, role) => new { item.MemberId, item.RoleId, role.Position })
            .ToListAsync(cancellationToken);

        // Roles are listed highest first, matching how clients display them.
        var roles = assignments.GroupBy(item => item.MemberId).ToDictionary(
            group => group.Key,
            group => (IReadOnlyList<Guid>)group.OrderByDescending(item => item.Position).Select(item => item.RoleId).ToList());

        return members.Select(member => new MemberResponse(
            member.Id, member.Issuer, member.Subject, member.Username, member.DisplayName, member.Bio, member.Avatar,
            member.ProfileVersion, member.JoinedAt, member.Id == ownerId, roles.GetValueOrDefault(member.Id, []))).ToList();
    }
}
