// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Guild.Configuration;
using Microsoft.EntityFrameworkCore;
using Microsoft.EntityFrameworkCore.Design;

namespace Binguschat.Guild.Database;

public sealed class GuildDbContextFactory : IDesignTimeDbContextFactory<GuildDbContext>
{
    public GuildDbContext CreateDbContext(string[] args)
    {
        var path = ConfigLoader.ResolvePath(args)
            ?? throw new ArgumentException("Usage: dotnet ef <command> -- --config <path>");
        var config = ConfigLoader.Load(path);

        var options = new DbContextOptionsBuilder<GuildDbContext>();
        DatabaseConfiguration.Configure(options, config.Database);
        return new GuildDbContext(options.Options);
    }
}
