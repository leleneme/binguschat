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
