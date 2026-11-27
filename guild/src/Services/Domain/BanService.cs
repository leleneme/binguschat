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

public sealed class BanService(GuildDbContext db, GuildAdministration administration)
{
    public static readonly ApiFailure NotFound = new(404, "ban_not_found", "That member is not banned");

    public async Task<Outcome<IReadOnlyList<BanResponse>>> ListAsync(Guid actorId, CancellationToken cancellationToken)
    {
        var actor = await administration.LoadActorAsync(actorId, cancellationToken);

        if (actor is not { Permissions.BanMembers: true })
        {
            return Outcome<IReadOnlyList<BanResponse>>.Fail(GuildAdministration.MissingPermission);
        }

        var bans = await db.Bans
            .Join(db.Members, ban => ban.MemberId, member => member.Id, (ban, member) => new { ban, member })
            .OrderBy(item => item.ban.CreatedAt).ThenBy(item => item.ban.MemberId)
            .Select(item => new BanResponse(item.ban.MemberId, item.member.Username, item.member.DisplayName,
                item.ban.Reason, item.ban.CreatedByMemberId, item.ban.CreatedAt))
            .ToListAsync(cancellationToken);

        return Outcome<IReadOnlyList<BanResponse>>.Success(bans);
    }

    /// <summary>
    /// Bans an identity that has been a member, ending any current membership. Banning an already banned
    /// member keeps the original ban.
    /// </summary>
    public Task<Outcome<bool>> BanAsync(Guid actorId, Guid targetId, string? reason, CancellationToken cancellationToken) =>
        administration.RunAsync<bool>(actorId, async (actor, now) =>
        {
            if (!actor.Permissions.BanMembers)
            {
                return Outcome<bool>.Fail(GuildAdministration.MissingPermission);
            }

            // Lock the member row so a concurrent sign-in cannot slip between the ban and its check.
            int found = await db.Members.Where(member => member.Id == targetId)
                .ExecuteUpdateAsync(setters => setters.SetProperty(member => member.Version, Guid.NewGuid()), cancellationToken);

            if (found == 0)
            {
                return Outcome<bool>.Fail(GuildAdministration.MemberNotFound);
            }

            if (!actor.Rank.Outranks(await administration.RankOfAsync(targetId, cancellationToken)))
            {
                return Outcome<bool>.Fail(GuildAdministration.InsufficientRank);
            }

            if (await db.Bans.AnyAsync(ban => ban.MemberId == targetId, cancellationToken))
            {
                return Outcome<bool>.Success(true);
            }

            db.Bans.Add(new Ban { MemberId = targetId, CreatedByMemberId = actor.MemberId, Reason = reason, CreatedAt = now });
            await administration.RemoveMembershipAsync(targetId, now, cancellationToken);
            administration.Audit(actor.MemberId, "member.ban", now, targetMemberId: targetId);

            return Outcome<bool>.Success(true);
        }, cancellationToken);

    /// <summary>Lifts a ban. The identity can then rejoin under the guild's current membership rules.</summary>
    public Task<Outcome<bool>> UnbanAsync(Guid actorId, Guid targetId, CancellationToken cancellationToken) =>
        administration.RunAsync<bool>(actorId, async (actor, now) =>
        {
            if (!actor.Permissions.BanMembers)
            {
                return Outcome<bool>.Fail(GuildAdministration.MissingPermission);
            }

            if (await db.Bans.Where(ban => ban.MemberId == targetId).ExecuteDeleteAsync(cancellationToken) == 0)
            {
                return Outcome<bool>.Fail(NotFound);
            }

            administration.Audit(actor.MemberId, "member.unban", now, targetMemberId: targetId);
            return Outcome<bool>.Success(true);
        }, cancellationToken);
}
