// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Guild.Database;
using Binguschat.Guild.Database.Models;
using Binguschat.Guild.Http;
using Binguschat.Guild.Models;
using Binguschat.Guild.Models.Requests;
using Binguschat.Guild.Models.Responses;
using Binguschat.Guild.Services.Core;
using Microsoft.EntityFrameworkCore;

namespace Binguschat.Guild.Services.Domain;

/// <summary>
/// Roles are ranked by a dense position: everyone is 0 and custom roles are 1..N, highest last.
/// Members can only manage roles strictly below their own highest role.
/// </summary>
public sealed class RoleService(GuildDbContext db, GuildAdministration administration, GuildIdentity identity)
{
    public const int MaxRoles = 250;

    public static readonly ApiFailure NotFound = new(404, "role_not_found", "Role not found");
    public static readonly ApiFailure TooMany = new(409, "too_many_roles", "The guild has the maximum number of roles");
    public static readonly ApiFailure EveryoneFixed = new(422, "everyone_role_fixed", "The everyone role cannot be renamed, moved or deleted");
    public static readonly ApiFailure InvalidPosition = new(422, "invalid_position", "Position must be between 1 and the number of custom roles");

    public async Task<IReadOnlyList<RoleResponse>> ListAsync(CancellationToken cancellationToken)
    {
        var roles = await db.Roles.OrderByDescending(role => role.Position).ToListAsync(cancellationToken);
        return roles.Select(Describe).ToList();
    }

    /// <summary>Creates a role at the bottom of the custom roles, just above everyone.</summary>
    public Task<Outcome<RoleResponse>> CreateAsync(Guid actorId, CreateRoleRequest request, CancellationToken cancellationToken) =>
        administration.RunAsync<RoleResponse>(actorId, async (actor, now) =>
        {
            if (!actor.Permissions.ManageRoles)
            {
                return Outcome<RoleResponse>.Fail(GuildAdministration.MissingPermission);
            }

            var permissions = (request.Permissions ?? new PermissionPatch()).ApplyTo(PermissionSet.NewRole);

            if (!actor.Permissions.CanGrant(PermissionSet.NewRole, permissions))
            {
                return Outcome<RoleResponse>.Fail(GuildAdministration.CannotGrant);
            }

            var ordered = await CustomRolesAsync(cancellationToken);

            if (ordered.Count >= MaxRoles)
            {
                return Outcome<RoleResponse>.Fail(TooMany);
            }

            var role = new Role { Name = request.Name!, Color = request.Color ?? 0, Position = -1, CreatedAt = now, UpdatedAt = now };
            permissions.ApplyTo(role);

            db.Roles.Add(role);
            await db.SaveChangesAsync(cancellationToken);

            ordered.Insert(0, role);
            await RenumberAsync(ordered, cancellationToken);

            administration.Audit(actor.MemberId, "role.create", now, targetRoleId: role.Id);
            await administration.EmitAsync(EventTypes.RoleCreated, now, cancellationToken, resourceId: role.Id);
            return Outcome<RoleResponse>.Success(Describe(role));
        }, cancellationToken);

    public Task<Outcome<RoleResponse>> UpdateAsync(
        Guid actorId, Guid roleId, UpdateRoleRequest request, CancellationToken cancellationToken) =>
        administration.RunAsync<RoleResponse>(actorId, async (actor, now) =>
        {
            if (!actor.Permissions.ManageRoles)
            {
                return Outcome<RoleResponse>.Fail(GuildAdministration.MissingPermission);
            }

            var role = await db.Roles.SingleOrDefaultAsync(item => item.Id == roleId, cancellationToken);

            if (role is null)
            {
                return Outcome<RoleResponse>.Fail(NotFound);
            }

            if (!actor.Rank.CanManageRole(role.Position))
            {
                return Outcome<RoleResponse>.Fail(GuildAdministration.InsufficientRank);
            }

            bool everyone = role.Position == 0;

            if (everyone && (request.Name is not null || request.Position is not null))
            {
                return Outcome<RoleResponse>.Fail(EveryoneFixed);
            }

            var current = PermissionSet.Of(role);
            var permissions = request.Permissions?.ApplyTo(current) ?? current;

            if (!actor.Permissions.CanGrant(current, permissions))
            {
                return Outcome<RoleResponse>.Fail(GuildAdministration.CannotGrant);
            }

            role.Name = request.Name ?? role.Name;
            role.Color = request.Color ?? role.Color;
            role.UpdatedAt = now;
            permissions.ApplyTo(role);

            await db.Roles.Where(item => item.Id == role.Id).ExecuteUpdateAsync(setters => setters
                .SetProperty(item => item.Name, role.Name)
                .SetProperty(item => item.Color, role.Color)
                .SetProperty(item => item.UpdatedAt, now)
                .SetProperty(item => item.ManageGuild, role.ManageGuild)
                .SetProperty(item => item.ManageRoles, role.ManageRoles)
                .SetProperty(item => item.ManageInvites, role.ManageInvites)
                .SetProperty(item => item.KickMembers, role.KickMembers)
                .SetProperty(item => item.BanMembers, role.BanMembers)
                .SetProperty(item => item.ManageChannels, role.ManageChannels)
                .SetProperty(item => item.ManageEmojis, role.ManageEmojis)
                .SetProperty(item => item.ViewChannel, role.ViewChannel)
                .SetProperty(item => item.ReadHistory, role.ReadHistory)
                .SetProperty(item => item.SendMessages, role.SendMessages)
                .SetProperty(item => item.ManageMessages, role.ManageMessages)
                .SetProperty(item => item.ModerateVoice, role.ModerateVoice)
                .SetProperty(item => item.Connect, role.Connect)
                .SetProperty(item => item.Speak, role.Speak)
                .SetProperty(item => item.Video, role.Video)
                .SetProperty(item => item.Stream, role.Stream), cancellationToken);

            if (request.Position is { } position && position != role.Position)
            {
                var ordered = await CustomRolesAsync(cancellationToken);

                // The new position must also stay strictly below the actor's highest role.
                if (position > ordered.Count || !actor.Rank.CanManageRole(position))
                {
                    return Outcome<RoleResponse>.Fail(position > ordered.Count ? InvalidPosition : GuildAdministration.InsufficientRank);
                }

                ordered.RemoveAll(item => item.Id == role.Id);
                ordered.Insert(position - 1, role);
                await RenumberAsync(ordered, cancellationToken);
            }

            administration.Audit(actor.MemberId, "role.update", now, targetRoleId: role.Id);
            await administration.EmitAsync(EventTypes.RoleUpdated, now, cancellationToken, resourceId: role.Id);
            return Outcome<RoleResponse>.Success(Describe(role));
        }, cancellationToken);

    public Task<Outcome<bool>> DeleteAsync(Guid actorId, Guid roleId, CancellationToken cancellationToken) =>
        administration.RunAsync<bool>(actorId, async (actor, now) =>
        {
            if (!actor.Permissions.ManageRoles)
            {
                return Outcome<bool>.Fail(GuildAdministration.MissingPermission);
            }

            var role = await db.Roles.SingleOrDefaultAsync(item => item.Id == roleId, cancellationToken);

            if (role is null)
            {
                return Outcome<bool>.Fail(NotFound);
            }

            if (role.Position == 0 || role.Id == identity.GuildId)
            {
                return Outcome<bool>.Fail(EveryoneFixed);
            }

            if (!actor.Rank.CanManageRole(role.Position))
            {
                return Outcome<bool>.Fail(GuildAdministration.InsufficientRank);
            }

            // Assignments cascade with the role.
            await db.Roles.Where(item => item.Id == role.Id).ExecuteDeleteAsync(cancellationToken);
            await RenumberAsync(await CustomRolesAsync(cancellationToken), cancellationToken);

            administration.Audit(actor.MemberId, "role.delete", now, targetRoleId: role.Id);
            await administration.EmitAsync(EventTypes.RoleDeleted, now, cancellationToken, resourceId: role.Id);
            return Outcome<bool>.Success(true);
        }, cancellationToken);

    private Task<List<Role>> CustomRolesAsync(CancellationToken cancellationToken) =>
        db.Roles.Where(role => role.Position != 0).OrderBy(role => role.Position).ToListAsync(cancellationToken);

    // Assigns positions 1..N in list order. Positions are unique, so all custom roles first move to
    // negative positions; otherwise an intermediate update could collide with a role not yet moved.
    private async Task RenumberAsync(List<Role> ordered, CancellationToken cancellationToken)
    {
        await db.Roles.Where(role => role.Position != 0)
            .ExecuteUpdateAsync(setters => setters.SetProperty(role => role.Position, role => -role.Position - 1000), cancellationToken);

        for (int index = 0; index < ordered.Count; index++)
        {
            var id = ordered[index].Id;
            int position = index + 1;
            ordered[index].Position = position;

            await db.Roles.Where(role => role.Id == id)
                .ExecuteUpdateAsync(setters => setters.SetProperty(role => role.Position, position), cancellationToken);
        }
    }

    public static RoleResponse Describe(Role role) =>
        new(role.Id, role.Name, role.Color, role.Position, role.Position == 0, PermissionSet.Of(role));
}
