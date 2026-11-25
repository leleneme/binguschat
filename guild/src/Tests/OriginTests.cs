// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Net;
using Binguschat.Guild.Administration;
using Binguschat.Guild.Configuration;
using Binguschat.Guild.Services.Core;
using Binguschat.Guild.Services.Domain;
using Microsoft.EntityFrameworkCore;
using Xunit;

namespace Binguschat.Guild.Tests;

public sealed class OriginTests
{
    private const string Moved = "https://moved.guild.test";

    [Fact]
    public async Task Moving_the_origin_keeps_the_guild_and_requires_fresh_admission()
    {
        // Revoking every session would disturb the shared guild, so this test uses its own.
        await using var app = await TestApplication.StartAsync();
        var member = await app.JoinAsync();
        var guildId = await app.WithDbAsync(db => db.GuildSettings.Select(guild => guild.GuildId).SingleAsync());

        var change = await app.WithDbAsync(db => new OriginService(db).SetAsync(Moved, CancellationToken.None));

        Assert.Equal(OriginChangeStatus.Changed, change.Status);
        Assert.Equal(TestApplication.Origin, change.Previous);
        Assert.Equal(2, change.RevokedSessions);

        using (var revoked = await app.Client(member.Token).GetAsync("/api/v1/members/me"))
        {
            Assert.Equal(HttpStatusCode.Unauthorized, revoked.StatusCode);
        }

        await app.WithDbAsync(async db =>
        {
            var guild = await db.GuildSettings.SingleAsync();
            Assert.Equal(Moved, guild.Origin);
            Assert.Equal(guildId, guild.GuildId);

            Assert.True(await db.Members.AnyAsync(item => item.Id == member.Id));
            Assert.Equal(1, await db.AuditEntries.CountAsync(entry => entry.Action == "origin.set"));
        });

        var again = await app.WithDbAsync(db => new OriginService(db).SetAsync(Moved, CancellationToken.None));
        Assert.Equal(OriginChangeStatus.Unchanged, again.Status);

        // The next startup accepts only the new origin.
        await app.WithDbAsync(async db =>
        {
            await Assert.ThrowsAsync<InvalidOperationException>(() =>
                Setup(db, TestApplication.Origin).InitializeAsync(CancellationToken.None));

            await Setup(db, Moved).InitializeAsync(CancellationToken.None);
        });
    }

    private static GuildSetupService Setup(Database.GuildDbContext db, string origin) =>
        new(db, new AppConfig { Origin = origin, Guild = new GuildOptions { Name = "Test guild" } }, new GuildIdentity());
}
