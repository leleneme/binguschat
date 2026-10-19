// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Microsoft.EntityFrameworkCore;
using Npgsql;

namespace Binguschat.Id.Database;

public static class DatabaseFailures
{
    public static bool IsUnique(Exception error) => Find(error)?.SqlState == PostgresErrorCodes.UniqueViolation;

    public static bool IsConcurrency(Exception error) =>
        error is DbUpdateConcurrencyException ||
        Find(error)?.SqlState is PostgresErrorCodes.SerializationFailure or PostgresErrorCodes.DeadlockDetected;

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
