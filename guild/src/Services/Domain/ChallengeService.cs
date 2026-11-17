// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Guild.Database;
using Binguschat.Guild.Database.Models;
using Binguschat.Guild.Models.Responses;
using Binguschat.Guild.Services.Core;
using Microsoft.EntityFrameworkCore;

namespace Binguschat.Guild.Services.Domain;

public sealed class ChallengeService(GuildDbContext db)
{
    public const int MaxOutstanding = 10_000;
    public static readonly TimeSpan Lifetime = TimeSpan.FromMinutes(5);

    /// <summary>Creates a single-use challenge, or returns null when too many are outstanding.</summary>
    public async Task<ChallengeResponse?> CreateAsync(CancellationToken cancellationToken)
    {
        var now = DateTimeOffset.UtcNow;
        var live = db.AdmissionChallenges.Where(challenge => challenge.ExpiresAt > now);

        if (await live.CountAsync(cancellationToken) >= MaxOutstanding)
        {
            return null;
        }

        // Expired and consumed challenges have no further use; clear them while the table is small.
        await db.AdmissionChallenges.Where(challenge => challenge.ExpiresAt <= now).ExecuteDeleteAsync(cancellationToken);

        var secret = Secrets.Generate();
        var challenge = new AdmissionChallenge { SecretHash = Secrets.Hash(secret), CreatedAt = now, ExpiresAt = now + Lifetime };

        db.AdmissionChallenges.Add(challenge);
        await db.SaveChangesAsync(cancellationToken);

        return new ChallengeResponse(secret, challenge.ExpiresAt);
    }

    /// <summary>Consumes a challenge inside the caller's transaction. Returns false if it is unknown, used or expired.</summary>
    public async Task<bool> ConsumeAsync(string challenge, DateTimeOffset now, CancellationToken cancellationToken)
    {
        var hash = Secrets.Hash(challenge);

        int consumed = await db.AdmissionChallenges
            .Where(item => item.SecretHash == hash && item.ConsumedAt == null && item.ExpiresAt > now)
            .ExecuteUpdateAsync(setters => setters.SetProperty(item => item.ConsumedAt, now), cancellationToken);

        return consumed == 1;
    }
}
