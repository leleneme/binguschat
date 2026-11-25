// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Data;
using Binguschat.Guild.Database;
using Binguschat.Guild.Database.Models;
using Microsoft.EntityFrameworkCore;

namespace Binguschat.Guild.Administration;

public enum OriginChangeStatus
{
    Changed,
    Unchanged,
    NotInitialized
}

public sealed record OriginChange(OriginChangeStatus Status, string? Previous = null, int RevokedSessions = 0);

public sealed class OriginService(GuildDbContext db)
{
    public async Task<OriginChange> SetAsync(string origin, CancellationToken cancellationToken)
    {
        await using var transaction = await db.Database.BeginTransactionAsync(IsolationLevel.Serializable, cancellationToken);
        var guild = await db.GuildSettings.SingleOrDefaultAsync(cancellationToken);

        if (guild is null)
        {
            return new OriginChange(OriginChangeStatus.NotInitialized);
        }

        if (guild.Origin == origin)
        {
            return new OriginChange(OriginChangeStatus.Unchanged);
        }

        var now = DateTimeOffset.UtcNow;

        await db.GuildSettings.Where(item => item.Id == 1).ExecuteUpdateAsync(setters => setters
            .SetProperty(item => item.Origin, origin)
            .SetProperty(item => item.UpdatedAt, now)
            .SetProperty(item => item.Version, Guid.NewGuid()), cancellationToken);

        int revoked = await db.GuildSessions.Where(session => session.RevokedAt == null)
            .ExecuteUpdateAsync(setters => setters.SetProperty(session => session.RevokedAt, now), cancellationToken);

        db.AuditEntries.Add(new AuditEntry { Action = "origin.set", CreatedAt = now });
        await db.SaveChangesAsync(cancellationToken);
        await transaction.CommitAsync(cancellationToken);

        return new OriginChange(OriginChangeStatus.Changed, guild.Origin, revoked);
    }
}
