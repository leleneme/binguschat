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
        error is PostgresException { SqlState: PostgresErrorCodes.SerializationFailure or PostgresErrorCodes.DeadlockDetected } ||
        error is DbUpdateException { InnerException: PostgresException { SqlState: PostgresErrorCodes.UniqueViolation or PostgresErrorCodes.SerializationFailure } } ||
        // EF wraps transient provider errors, which include serialization failures, in InvalidOperationException.
        error is InvalidOperationException { InnerException: { } inner } && IsConcurrency(inner);
}
