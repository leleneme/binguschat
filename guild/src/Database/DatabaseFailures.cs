// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Microsoft.EntityFrameworkCore;
using Npgsql;

namespace Binguschat.Guild.Database;

public static class DatabaseFailures
{
    /// <summary>Failures caused by a concurrent transaction; the request can safely be retried.</summary>
    public static bool IsConcurrency(Exception error) =>
        error is DbUpdateConcurrencyException ||
        Find(error)?.SqlState switch
        {
            PostgresErrorCodes.SerializationFailure or PostgresErrorCodes.DeadlockDetected => true,
            PostgresErrorCodes.UniqueViolation => error is DbUpdateException,
            _ => false
        };

    private static PostgresException? Find(Exception? error)
    {
        while (error is not null)
        {
            if (error is PostgresException postgres)
            {
                return postgres;
            }

            error = error.InnerException;
        }

        return null;
    }
}
