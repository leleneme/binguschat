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
using Binguschat.Guild.Services.Events;
using Microsoft.EntityFrameworkCore;

namespace Binguschat.Guild.Administration;

public sealed class OwnerService(GuildDbContext db, EventLog events, ILogger<OwnerService> logger)
{
    public async Task<ApiFailure?> SetAsync(SetOwnerRequest request, CancellationToken cancellationToken)
    {
        var result = await events.RunAsync<Guid?>(async now =>
        {
            var guild = await db.GuildSettings.SingleAsync(cancellationToken);
            var member = await db.Members.SingleOrDefaultAsync(
                item => item.Issuer == request.Issuer && item.Subject == request.Subject, cancellationToken);

            if (member is not null && guild.OwnerMemberId == member.Id)
            {
                return Outcome<Guid?>.Success(null);
            }

            if (guild.OwnerMemberId is not null && !request.Replace)
            {
                return Outcome<Guid?>.Fail(new(409, "owner_already_configured", "An owner already exists; use --replace to transfer ownership"));
            }

            if (member is not null && (member.State == MemberStates.Left || await db.Bans.AnyAsync(ban => ban.MemberId == member.Id, cancellationToken)))
            {
                return Outcome<Guid?>.Fail(new(409, "owner_ineligible", "The selected member has left or is banned"));
            }

            if (member is null)
            {
                // Local provisioning reserves identity, but does not invent a profile or authenticate the account.
                member = new Member { Issuer = request.Issuer!, Subject = request.Subject, CreatedAt = now };
                db.Members.Add(member);
            }

            db.AuditEntries.Add(new AuditEntry { Action = "owner.set", TargetMemberId = member.Id, CreatedAt = now });
            await db.SaveChangesAsync(cancellationToken);

            await db.GuildSettings.Where(item => item.Id == 1).ExecuteUpdateAsync(setters => setters
                .SetProperty(item => item.OwnerMemberId, member.Id)
                .SetProperty(item => item.UpdatedAt, now), cancellationToken);

            // Ownership changes everyone's ranks, so clients refresh guild state.
            await events.AppendAsync(EventTypes.GuildUpdated, now, cancellationToken);
            return Outcome<Guid?>.Success(member.Id);
        }, cancellationToken);

        if (result.Value is { } ownerId)
        {
            logger.LogInformation("Local operator set guild owner to member {MemberId}", ownerId);
        }

        return result.Failure;
    }
}
