// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Microsoft.EntityFrameworkCore;

namespace Binguschat.Id.Database;

public static class CredentialRevocation
{
    /// <summary>
    /// Invalidates everything issued to the user: bumps the security generation and deletes
    /// sessions, account tokens and pending email changes. Must run inside the caller's transaction.
    /// </summary>
    public static async Task RevokeCredentialsAsync(
        this IdDbContext db, Guid userId, DateTimeOffset now, CancellationToken cancellationToken)
    {
        await db.Users.Where(user => user.Id == userId).ExecuteUpdateAsync(setters => setters
            .SetProperty(user => user.SecurityGeneration, user => user.SecurityGeneration + 1)
            .SetProperty(user => user.UpdatedAt, now), cancellationToken);

        await db.IdSessions.Where(session => session.UserId == userId).ExecuteDeleteAsync(cancellationToken);
        await db.AccountTokens.Where(token => token.UserId == userId).ExecuteDeleteAsync(cancellationToken);
        await db.EmailChanges.Where(change => change.UserId == userId).ExecuteDeleteAsync(cancellationToken);
    }
}
