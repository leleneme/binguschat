// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Id.Configuration;
using Microsoft.EntityFrameworkCore;
using Microsoft.EntityFrameworkCore.Design;

namespace Binguschat.Id.Database;

public sealed class IdDbContextFactory : IDesignTimeDbContextFactory<IdDbContext>
{
    public IdDbContext CreateDbContext(string[] args)
    {
        var configFile = args switch
        {
            ["--config", var path] => path,
            [] => File.Exists("config/local.toml") ? "config/local.toml" : "id/config/local.toml",
            _ => throw new ArgumentException("Usage: dotnet ef <command> -- --config <path>")
        };

        var config = ConfigLoader.Load(configFile);
        var options = new DbContextOptionsBuilder<IdDbContext>();

        DatabaseConfiguration.Configure(options, config.Database);
        return new IdDbContext(options.Options);
    }
}
