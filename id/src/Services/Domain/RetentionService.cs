// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Data;
using Binguschat.Id.Configuration;
using Binguschat.Id.Database;
using Binguschat.Id.Database.Models;
using Microsoft.EntityFrameworkCore;

namespace Binguschat.Id.Services.Domain;

public sealed class RetentionService(IdDbContext db, AppConfig config, IServiceScopeFactory scopes, ILogger<RetentionService> logger)
{
    public Task SessionsAsync(CancellationToken cancellationToken)
    {
        var now = DateTimeOffset.UtcNow;
        return DeleteBatchAsync(db.IdSessions.Where(item => item.ExpiresAt <= now).OrderBy(item => item.ExpiresAt), cancellationToken, "Id");
    }

    public Task ResetTokensAsync(CancellationToken cancellationToken)
    {
        var now = DateTimeOffset.UtcNow;
        return DeleteBatchAsync(db.AccountTokens.Where(item => item.ExpiresAt <= now).OrderBy(item => item.ExpiresAt), cancellationToken);
    }

    public Task EmailChangesAsync(CancellationToken cancellationToken)
    {
        var now = DateTimeOffset.UtcNow;
        return DeleteBatchAsync(db.EmailChanges.Where(item => item.ExpiresAt <= now).OrderBy(item => item.ExpiresAt), cancellationToken);
    }

    public Task VerificationsAsync(CancellationToken cancellationToken)
    {
        var now = DateTimeOffset.UtcNow;
        return DeleteBatchAsync(db.EmailVerifications.Where(item => item.ExpiresAt <= now)
            .OrderBy(item => item.ExpiresAt), cancellationToken);
    }

    public async Task EmailSendLimitsAsync(CancellationToken cancellationToken)
    {
        var now = DateTimeOffset.UtcNow;
        var windowEnded = now - EmailSendLimits.Window;

        // A limit can go once its cooldown and hourly window have both passed; a later send starts afresh.
        var expired = db.EmailSendLimits.Where(item => item.NextSendAt <= now && item.WindowStartedAt <= windowEnded);
        var keys = await expired.OrderBy(item => item.WindowStartedAt)
            .Select(item => new { item.UserId, item.Purpose })
            .Take(config.Retention.BatchSize).ToListAsync(cancellationToken);

        foreach (var purpose in keys.GroupBy(item => item.Purpose))
        {
            var users = purpose.Select(item => item.UserId).ToList();
            await expired.Where(item => item.Purpose == purpose.Key && users.Contains(item.UserId))
                .ExecuteDeleteAsync(cancellationToken);
        }
    }

    public Task InvitesAsync(CancellationToken cancellationToken)
    {
        var now = DateTimeOffset.UtcNow;
        return DeleteBatchAsync(db.Invites.Where(item => item.ExpiresAt <= now || item.RevokedAt != null || item.RemainingUses <= 0)
            .OrderBy(item => item.ExpiresAt), cancellationToken, "Id");
    }

    public async Task UsernamesAsync(CancellationToken cancellationToken)
    {
        await using var transaction = await db.Database.BeginTransactionAsync(IsolationLevel.Serializable, cancellationToken);
        var now = DateTimeOffset.UtcNow;

        var oldest = await db.ReservedUsernames.OrderBy(item => item.ReservedAt).ThenBy(item => item.Username)
            .Take(config.Retention.BatchSize).ToListAsync(cancellationToken);

        // Calendar-month arithmetic is shared with availability checks, evaluated in UTC.
        var expired = oldest.Where(item => item.ReservedAt.AddMonths(3) <= now).Select(item => item.Username).ToArray();
        if (expired.Length > 0)
        {
            await db.ReservedUsernames.Where(item => expired.Contains(item.Username)).ExecuteDeleteAsync(cancellationToken);
        }

        await transaction.CommitAsync(cancellationToken);
    }

    public async Task AbandonedAccountsAsync(CancellationToken cancellationToken)
    {
        var now = DateTimeOffset.UtcNow;
        var cutoff = now.AddDays(-config.Retention.AbandonedUnverifiedDays);

        var ids = await Abandoned(db, now, cutoff).OrderBy(user => user.CreatedAt).ThenBy(user => user.Id)
            .Select(user => user.Id).Take(config.Retention.BatchSize).ToListAsync(cancellationToken);

        foreach (var id in ids)
        {
            try
            {
                // Isolate tracked writes and rollbacks between accounts.
                await using var scope = scopes.CreateAsyncScope();
                var database = scope.ServiceProvider.GetRequiredService<IdDbContext>();
                var accounts = scope.ServiceProvider.GetRequiredService<AccountService>();
                await using var transaction = await database.Database.BeginTransactionAsync(IsolationLevel.Serializable, cancellationToken);

                var currentTime = DateTimeOffset.UtcNow;
                var eligible = Abandoned(database, currentTime, currentTime.AddDays(-config.Retention.AbandonedUnverifiedDays))
                    .Where(user => user.Id == id);
                int locked = await eligible.ExecuteUpdateAsync(setters => setters.SetProperty(user => user.Version, Guid.NewGuid()), cancellationToken);
                if (locked == 0)
                {
                    continue;
                }

                var user = await database.Users.SingleAsync(user => user.Id == id, cancellationToken);
                await accounts.DeleteLockedAsync(user, currentTime, cancellationToken);
                await transaction.CommitAsync(cancellationToken);
            }
            catch (OperationCanceledException) when (cancellationToken.IsCancellationRequested)
            {
                throw;
            }
            catch (Exception error)
            {
                logger.LogWarning("Abandoned-account cleanup failed ({Type}); will retry", error.GetType().Name);
            }
        }
    }

    private static IQueryable<User> Abandoned(IdDbContext database, DateTimeOffset now, DateTimeOffset cutoff) =>
        database.Users.Where(user => user.State == "active" && user.ActivationPending && !user.EmailVerified &&
            user.CreatedAt <= cutoff && user.UpdatedAt <= cutoff &&
            !database.IdSessions.Any(session => session.UserId == user.Id && session.ExpiresAt > now) &&
            !database.EmailVerifications.Any(verification => verification.UserId == user.Id && verification.ExpiresAt > now));

    private async Task DeleteBatchAsync<T>(
        IQueryable<T> eligible, CancellationToken cancellationToken, string key = "UserId") where T : class
    {
        var ids = await eligible.Select(item => EF.Property<Guid>(item, key))
            .Take(config.Retention.BatchSize).ToListAsync(cancellationToken);

        if (ids.Count == 0)
        {
            return;
        }

        // Keep expiry predicates on the DELETE itself: a concurrent renewal or code rotation wins.
        await eligible.Where(item => ids.Contains(EF.Property<Guid>(item, key))).ExecuteDeleteAsync(cancellationToken);
    }
}
