// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Guild.Database;
using Binguschat.Guild.Http;
using Binguschat.Guild.Models;
using Binguschat.Guild.Models.Responses;
using Microsoft.EntityFrameworkCore;

namespace Binguschat.Guild.Services.Domain;

public sealed class AuditService(GuildDbContext db, GuildAdministration administration)
{
    public const int MaxPageSize = 100;

    public static readonly ApiFailure NotFound = new(404, "audit_entry_not_found", "That audit entry no longer exists");

    /// <summary>Entries newest first; pass the last ID seen as <paramref name="before"/> for the next page.</summary>
    public async Task<Outcome<IReadOnlyList<AuditEntryResponse>>> ListAsync(
        Guid actorId, Guid? before, int limit, CancellationToken cancellationToken)
    {
        var actor = await administration.LoadActorAsync(actorId, cancellationToken);

        if (actor is not { Permissions.ManageGuild: true })
        {
            return Outcome<IReadOnlyList<AuditEntryResponse>>.Fail(GuildAdministration.MissingPermission);
        }

        var entries = db.AuditEntries.AsQueryable();

        if (before is { } id)
        {
            var anchor = await db.AuditEntries.Where(entry => entry.Id == id)
                .Select(entry => new { entry.Id, entry.CreatedAt })
                .SingleOrDefaultAsync(cancellationToken);

            if (anchor is null)
            {
                return Outcome<IReadOnlyList<AuditEntryResponse>>.Fail(NotFound);
            }

            entries = entries.Where(entry => entry.CreatedAt < anchor.CreatedAt ||
                (entry.CreatedAt == anchor.CreatedAt && entry.Id.CompareTo(anchor.Id) < 0));
        }

        var page = await entries
            .OrderByDescending(entry => entry.CreatedAt).ThenByDescending(entry => entry.Id)
            .Take(Math.Clamp(limit, 1, MaxPageSize))
            .Select(entry => new AuditEntryResponse(
                entry.Id,
                entry.Action,
                entry.ActorMemberId,
                db.Members.Where(member => member.Id == entry.ActorMemberId)
                    .Select(member => member.DisplayName ?? member.Username).FirstOrDefault(),
                entry.TargetMemberId,
                db.Members.Where(member => member.Id == entry.TargetMemberId)
                    .Select(member => member.DisplayName ?? member.Username).FirstOrDefault(),
                entry.TargetRoleId,
                db.Roles.Where(role => role.Id == entry.TargetRoleId).Select(role => role.Name).FirstOrDefault(),
                entry.TargetChannelId,
                db.Channels.Where(channel => channel.Id == entry.TargetChannelId).Select(channel => channel.Name).FirstOrDefault(),
                entry.CreatedAt))
            .ToListAsync(cancellationToken);

        return Outcome<IReadOnlyList<AuditEntryResponse>>.Success(page);
    }
}
