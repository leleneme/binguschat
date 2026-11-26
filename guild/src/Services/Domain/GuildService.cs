// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Guild.Database;
using Binguschat.Guild.Models;
using Binguschat.Guild.Models.Requests;
using Binguschat.Guild.Models.Responses;
using Binguschat.Guild.Services.Core;
using Microsoft.EntityFrameworkCore;

namespace Binguschat.Guild.Services.Domain;

public sealed class GuildService(GuildDbContext db, GuildAdministration administration, GuildIdentity identity)
{
    public Task<GuildResponse> GetAsync(CancellationToken cancellationToken) =>
        db.GuildSettings
            .Select(guild => new GuildResponse(guild.GuildId, guild.Origin, guild.Name, guild.MembershipMode, guild.OwnerMemberId))
            .SingleAsync(cancellationToken);

    public async Task<Outcome<GuildResponse>> UpdateAsync(Guid actorId, UpdateGuildRequest request, CancellationToken cancellationToken)
    {
        long sequence = 0;

        var result = await administration.RunAsync<GuildResponse>(actorId, async (actor, now) =>
        {
            if (!actor.Permissions.ManageGuild)
            {
                return Outcome<GuildResponse>.Fail(GuildAdministration.MissingPermission);
            }

            var guild = await db.GuildSettings.SingleAsync(cancellationToken);
            var name = request.Name ?? guild.Name;
            var mode = request.MembershipMode ?? guild.MembershipMode;

            await db.GuildSettings.Where(item => item.Id == 1).ExecuteUpdateAsync(setters => setters
                .SetProperty(item => item.Name, name)
                .SetProperty(item => item.MembershipMode, mode)
                .SetProperty(item => item.UpdatedAt, now), cancellationToken);

            administration.Audit(actor.MemberId, "guild.update", now);
            sequence = await administration.EmitAsync(EventTypes.GuildUpdated, now, cancellationToken);
            return Outcome<GuildResponse>.Success(new GuildResponse(guild.GuildId, guild.Origin, name, mode, guild.OwnerMemberId));
        }, cancellationToken);

        // Discovery publishes the membership mode from memory; update it only once the change committed.
        if (result.Value is { } guild)
        {
            identity.SetMembershipMode(guild.MembershipMode, sequence);
        }

        return result;
    }
}
