// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Net;
using System.Net.Http.Json;
using System.Text.Json;
using Binguschat.Id.Database;
using Binguschat.Id.Database.Models;
using Binguschat.Id.Models;
using Binguschat.Id.Models.Responses;
using Binguschat.Id.Services.Core;
using Binguschat.Id.Services.Domain;
using Microsoft.EntityFrameworkCore;
using Xunit;

namespace Binguschat.Id.Tests;

public sealed class RetentionTests
{
    private static TestApplication App => TestProgram.App;

    [Fact]
    public async Task Cleanup_removes_expired_resources_but_preserves_active_records_and_resend_limits()
    {
        var account = await App.AccountAsync(verify: false);
        var expiredSession = Guid.NewGuid();
        var expiredInvite = Guid.NewGuid();
        string expiredName = "expired_" + Guid.NewGuid().ToString("N")[..8];
        string activeName = "active_" + Guid.NewGuid().ToString("N")[..8];

        await App.WithDbAsync(async db =>
        {
            var now = DateTimeOffset.UtcNow;

            db.IdSessions.Add(new IdSession { Id = expiredSession, UserId = account.Id, SecretHash = Secrets.Hash(Secrets.Generate()), CreatedAt = now.AddDays(-31), LastActivityAt = now.AddDays(-31), ExpiresAt = now.AddMinutes(-1) });
            db.AccountTokens.Add(new AccountToken { UserId = account.Id, SecretHash = Secrets.Hash(Secrets.Generate()), ExpiresAt = now.AddMinutes(-1) });
            db.EmailChanges.Add(new EmailChange { UserId = account.Id, Email = "unused_" + account.Email, SecretHash = Secrets.Hash(Secrets.Generate()), ExpiresAt = now.AddMinutes(-1) });
            db.Invites.Add(new Invite { Id = expiredInvite, SecretHash = Secrets.Hash(Secrets.Generate()), ExpiresAt = now.AddMinutes(-1) });
            db.ReservedUsernames.Add(new ReservedUsername { Username = expiredName, ReservedAt = now.AddMonths(-4) });
            db.ReservedUsernames.Add(new ReservedUsername { Username = activeName, ReservedAt = now.AddMonths(-2) });
            await db.SaveChangesAsync();

            await db.EmailVerifications.Where(item => item.UserId == account.Id).ExecuteUpdateAsync(setters => setters
                .SetProperty(item => item.ExpiresAt, now.AddMinutes(-1)));

            await db.EmailSendLimits.Where(item => item.UserId == account.Id).ExecuteUpdateAsync(setters => setters
                .SetProperty(item => item.NextSendAt, now.AddMinutes(-1))
                .SetProperty(item => item.WindowStartedAt, now));
        });

        await App.WithServiceAsync<RetentionService, bool>(async service =>
        {
            await service.SessionsAsync(CancellationToken.None);
            await service.ResetTokensAsync(CancellationToken.None);
            await service.EmailChangesAsync(CancellationToken.None);
            await service.InvitesAsync(CancellationToken.None);
            await service.UsernamesAsync(CancellationToken.None);
            await service.VerificationsAsync(CancellationToken.None);
            await service.EmailSendLimitsAsync(CancellationToken.None);
            return true;
        });

        await App.WithDbAsync(async db =>
        {
            Assert.False(await db.IdSessions.AnyAsync(item => item.Id == expiredSession));
            Assert.True(await db.IdSessions.AnyAsync(item => item.Id == account.SessionId));
            Assert.False(await db.AccountTokens.AnyAsync(item => item.UserId == account.Id));
            Assert.False(await db.EmailChanges.AnyAsync(item => item.UserId == account.Id));
            Assert.False(await db.Invites.AnyAsync(item => item.Id == expiredInvite));
            Assert.False(await db.ReservedUsernames.AnyAsync(item => item.Username == expiredName));
            Assert.True(await db.ReservedUsernames.AnyAsync(item => item.Username == activeName));

            // Expired codes go, but the send limit survives until its hourly window has passed.
            Assert.False(await db.EmailVerifications.AnyAsync(item => item.UserId == account.Id));
            Assert.True(await db.EmailSendLimits.AnyAsync(item => item.UserId == account.Id));

            await db.EmailSendLimits.Where(item => item.UserId == account.Id).ExecuteUpdateAsync(setters => setters
                .SetProperty(item => item.WindowStartedAt, DateTimeOffset.UtcNow.AddHours(-2)));
        });

        await App.WithServiceAsync<RetentionService>(service => service.EmailSendLimitsAsync(CancellationToken.None));
        await App.WithDbAsync(async db => Assert.False(await db.EmailSendLimits.AnyAsync(item => item.UserId == account.Id)));
    }

    [Fact]
    public async Task Abandoned_cleanup_preserves_live_sessions_and_valid_codes_and_uses_normal_deletion()
    {
        var abandoned = await App.AccountAsync(verify: false);
        var liveSession = await App.AccountAsync(verify: false);
        var liveCode = await App.AccountAsync(verify: false);
        var ids = new[] { abandoned.Id, liveSession.Id, liveCode.Id };

        await App.WithDbAsync(async db =>
        {
            await db.Users.Where(user => ids.Contains(user.Id)).ExecuteUpdateAsync(setters => setters
                .SetProperty(user => user.CreatedAt, DateTimeOffset.UtcNow.AddDays(-60))
                .SetProperty(user => user.UpdatedAt, DateTimeOffset.UtcNow.AddDays(-60)));

            await db.IdSessions.Where(item => item.UserId == abandoned.Id || item.UserId == liveCode.Id)
                .ExecuteUpdateAsync(setters => setters.SetProperty(item => item.ExpiresAt, DateTimeOffset.UtcNow.AddMinutes(-1)));

            await db.EmailVerifications.Where(item => item.UserId == abandoned.Id)
                .ExecuteUpdateAsync(setters => setters.SetProperty(item => item.ExpiresAt, DateTimeOffset.UtcNow.AddMinutes(-1)));
        });

        await App.WithServiceAsync<RetentionService>(service => service.AbandonedAccountsAsync(CancellationToken.None));

        await App.WithDbAsync(async db =>
        {
            var user = await db.Users.SingleAsync(item => item.Id == abandoned.Id);
            Assert.Equal("deleted", user.State);
            Assert.Null(user.Email);
            Assert.Null(user.PasswordHash);
            Assert.Null(user.RecoveryCodeHash);

            Assert.True(await db.ReservedUsernames.AnyAsync(item => item.Username == abandoned.Username));
            Assert.False(await db.EmailVerifications.AnyAsync(item => item.UserId == abandoned.Id));

            Assert.Equal("active", (await db.Users.SingleAsync(item => item.Id == liveSession.Id)).State);
            Assert.Equal("active", (await db.Users.SingleAsync(item => item.Id == liveCode.Id)).State);
        });
    }
}
