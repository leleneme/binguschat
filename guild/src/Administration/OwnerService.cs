// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Data;
using Binguschat.Guild.Database;
using Binguschat.Guild.Database.Models;
using Binguschat.Guild.Http;
using Binguschat.Guild.Models.Requests;
using Microsoft.EntityFrameworkCore;
using Npgsql;

namespace Binguschat.Guild.Administration;

public sealed class OwnerService(GuildDbContext db, ILogger<OwnerService> logger)
{
    public async Task<ApiFailure?> SetAsync(SetOwnerRequest request, CancellationToken cancellationToken)
    {
        try
        {
            await using var transaction = await db.Database.BeginTransactionAsync(IsolationLevel.Serializable, cancellationToken);

            // All ownership changes lock this singleton before inspecting or changing its owner.
            await db.GuildSettings.Where(guild => guild.Id == 1).ExecuteUpdateAsync(
                setters => setters.SetProperty(guild => guild.Version, Guid.NewGuid()), cancellationToken);

            var guild = await db.GuildSettings.SingleAsync(cancellationToken);
            var member = await db.Members.SingleOrDefaultAsync(
                item => item.Issuer == request.Issuer && item.Subject == request.Subject, cancellationToken);

            if (member is not null && guild.OwnerMemberId == member.Id)
            {
                return null;
            }

            if (guild.OwnerMemberId is not null && !request.Replace)
            {
                return new(409, "owner_already_configured", "An owner already exists; use --replace to transfer ownership");
            }

            if (member is not null && (member.State == "left" || await db.Bans.AnyAsync(ban => ban.MemberId == member.Id, cancellationToken)))
            {
                return new(409, "owner_ineligible", "The selected member has left or is banned");
            }

            if (member is null)
            {
                // Local provisioning reserves identity, but does not invent a profile or authenticate the account.
                member = new Member { Issuer = request.Issuer!, Subject = request.Subject };
                db.Members.Add(member);
            }

            db.AuditEntries.Add(new AuditEntry { Action = "owner.set", TargetMemberId = member.Id });
            await db.SaveChangesAsync(cancellationToken);

            await db.GuildSettings.Where(item => item.Id == 1).ExecuteUpdateAsync(setters => setters
                .SetProperty(item => item.OwnerMemberId, member.Id)
                .SetProperty(item => item.UpdatedAt, DateTimeOffset.UtcNow), cancellationToken);
            await transaction.CommitAsync(cancellationToken);

            logger.LogInformation("Local operator set guild owner to member {MemberId}", member.Id);
            return null;
        }
        catch (Exception error) when (error is DbUpdateConcurrencyException ||
            error is PostgresException { SqlState: PostgresErrorCodes.SerializationFailure or PostgresErrorCodes.DeadlockDetected } ||
            error is DbUpdateException { InnerException: PostgresException { SqlState: PostgresErrorCodes.UniqueViolation or PostgresErrorCodes.SerializationFailure } })
        {
            return new(503, "service_busy", "Concurrent update; try again shortly");
        }
    }
}
