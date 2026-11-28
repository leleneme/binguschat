// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Data;
using Binguschat.Guild.Configuration;
using Binguschat.Guild.Database;
using Binguschat.Guild.Database.Models;
using Binguschat.Guild.Services.Core;
using Microsoft.EntityFrameworkCore;

namespace Binguschat.Guild.Services.Domain;

public sealed class GuildSetupService(GuildDbContext db, AppConfig config, GuildIdentity identity)
{
    public async Task InitializeAsync(CancellationToken cancellationToken)
    {
        await using var transaction = await db.Database.BeginTransactionAsync(IsolationLevel.Serializable, cancellationToken);
        var guild = await db.GuildSettings.SingleOrDefaultAsync(cancellationToken);

        if (guild is null)
        {
            guild = new GuildSettings { Origin = config.Origin, Name = config.Guild.Name };
            db.GuildSettings.Add(guild);
            db.EventHeads.Add(new EventHead());

            // The everyone role shares the guild's ID and sits at position 0. Members can see, read and
            // send in every channel by default; nothing administrative.
            db.Roles.Add(new Role
            {
                Id = guild.GuildId,
                Name = "everyone",
                Position = 0,
                ViewChannel = true,
                ReadHistory = true,
                SendMessages = true,
                Connect = true,
                Speak = true
            });
            await db.SaveChangesAsync(cancellationToken);
        }
        else if (guild.Origin != config.Origin)
        {
            throw new InvalidOperationException("Configured origin differs from the persisted guild origin; refusing to serve a different identity");
        }

        await transaction.CommitAsync(cancellationToken);

        identity.Initialize(guild.Origin, guild.GuildId, guild.MembershipMode);
    }
}
