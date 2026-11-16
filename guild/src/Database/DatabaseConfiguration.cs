// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Guild.Configuration;
using Microsoft.EntityFrameworkCore;
using Npgsql;

namespace Binguschat.Guild.Database;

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
            ApplicationName = "binguschat-guild"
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
