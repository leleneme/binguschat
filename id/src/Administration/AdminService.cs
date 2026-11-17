// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Id.Database;
using Binguschat.Id.Models;
using Microsoft.EntityFrameworkCore;

namespace Binguschat.Id.Administration;

public sealed class AdminService(IdDbContext db, ILogger<AdminService> logger)
{
    public async Task<Outcome<bool>> UpdateAccessAsync(Guid id, string? state, CancellationToken cancellationToken)
    {
        try
        {
            await using var transaction = await db.Database.BeginTransactionAsync(cancellationToken);
            var users = db.Users.Where(user => user.Id == id && user.State != "deleted");

            int locked = await users.ExecuteUpdateAsync(setters => setters.SetProperty(user => user.Version, Guid.NewGuid()), cancellationToken);
            if (locked == 0)
            {
                return Outcome<bool>.Fail(ServiceError.UserNotFound);
            }

            var current = await users.Select(user => user.State).SingleAsync(cancellationToken);
            bool revoke = state is null || state == "suspended" && current != state;

            if (state is not null && current != state)
            {
                await users.ExecuteUpdateAsync(setters => setters.SetProperty(user => user.State, state)
                    .SetProperty(user => user.UpdatedAt, DateTimeOffset.UtcNow), cancellationToken);
            }

            if (revoke)
            {
                await users.ExecuteUpdateAsync(setters => setters
                    .SetProperty(user => user.SecurityGeneration, user => user.SecurityGeneration + 1), cancellationToken);

                await db.IdSessions.Where(item => item.UserId == id).ExecuteDeleteAsync(cancellationToken);
                await db.AccountTokens.Where(item => item.UserId == id).ExecuteDeleteAsync(cancellationToken);
                await db.EmailChanges.Where(item => item.UserId == id).ExecuteDeleteAsync(cancellationToken);
                await db.EmailVerifications.Where(item => item.UserId == id).ExecuteDeleteAsync(cancellationToken);
                await db.DataExports.Where(item => item.UserId == id).ExecuteDeleteAsync(cancellationToken);
            }

            await transaction.CommitAsync(cancellationToken);

            logger.LogInformation("Local operator performed {Action} for subject {Subject}", state ?? "revoke-sessions", id);
            return Outcome<bool>.Success(true);
        }
        catch (Exception error) when (DatabaseFailures.IsConcurrency(error))
        {
            return Outcome<bool>.Fail(ServiceError.Busy);
        }
    }
}
