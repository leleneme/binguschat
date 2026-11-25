// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Guild.Configuration;
using Binguschat.Guild.Database;
using Binguschat.Guild.Models;
using Microsoft.EntityFrameworkCore;

namespace Binguschat.Guild.Administration;

// Runs with the guild stopped and edits its database directly.
public static class OriginCommand
{
    private const string Usage = "Usage: binguschat-guild origin [--config <path>] set <origin>";

    public static async Task<int> RunAsync(string[] args)
    {
        string? path = null;
        if (args is ["--config", var file, .. var rest])
        {
            path = file;
            args = rest;
        }

        if (args is not ["set", var origin])
        {
            Console.Error.WriteLine(Usage);
            return args is [] or ["--help"] or ["help"] ? 0 : 2;
        }

        path ??= ConfigLoader.ResolvePath([])!;

        AppConfig config;
        try
        {
            config = ConfigLoader.Load(path);
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException or InvalidOperationException)
        {
            Console.Error.WriteLine(error is InvalidOperationException ? error.Message : "Cannot read the configuration file");
            return 2;
        }

        if (!InputRules.IsCanonicalOrigin(origin))
        {
            Console.Error.WriteLine("The origin must be a canonical HTTPS origin, such as https://guild.example");
            return 2;
        }

        if (origin != config.Origin)
        {
            Console.Error.WriteLine($"The configuration's origin is {config.Origin}; set it to {origin} first");
            return 2;
        }

        var options = new DbContextOptionsBuilder<GuildDbContext>();
        DatabaseConfiguration.Configure(options, config.Database);
        await using var db = new GuildDbContext(options.Options);

        var change = await new OriginService(db).SetAsync(origin, CancellationToken.None);

        switch (change.Status)
        {
            case OriginChangeStatus.NotInitialized:
                Console.Error.WriteLine("The guild has never started on this database; starting it stores the configured origin");
                return 1;
            case OriginChangeStatus.Unchanged:
                Console.WriteLine($"The guild's origin is already {origin}");
                return 0;
            default:
                Console.WriteLine($"Moved the guild from {change.Previous} to {origin} and revoked {change.RevokedSessions} sessions");
                return 0;
        }
    }
}
