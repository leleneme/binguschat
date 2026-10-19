using Binguschat.Id.Configuration;
using Microsoft.EntityFrameworkCore;
using Npgsql;

namespace Binguschat.Id.Database;

public static class DatabaseConfiguration
{
    public static void Configure(DbContextOptionsBuilder options, DatabaseOptions config)
    {
        options.UseNpgsql(BuildConnectionString(config))
            .UseSnakeCaseNamingConvention()
            .UseQueryTrackingBehavior(QueryTrackingBehavior.NoTracking);
    }

    private static string BuildConnectionString(DatabaseOptions config)
    {
        var connection = new NpgsqlConnectionStringBuilder(config.ConnectionString)
        {
            MaxPoolSize = config.MaxPoolSize,
            MinPoolSize = 1,
            Timeout = (config.ConnectionTimeoutMs + 999) / 1000,
            CommandTimeout = 15,
            ApplicationName = "binguschat-id"
        };

        if (config.Username is not null)
        {
            connection.Username = config.Username;
        }

        if (config.Password is not null)
        {
            connection.Password = config.Password;
        }

        return connection.ConnectionString;
    }
}
