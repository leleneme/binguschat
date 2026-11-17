// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Net;
using System.Net.Http.Json;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;
using Binguschat.Id.Database;
using Binguschat.Id.Database.Models;
using Binguschat.Id.Models.Responses;
using Binguschat.Id.Services.Core;
using Binguschat.Id.Services.Domain;
using Microsoft.EntityFrameworkCore;
using Xunit;

namespace Binguschat.Id.Tests;

public sealed class CredentialTests
{
    private static TestApplication App => TestProgram.App;

    [Fact]
    public async Task Verification_attempts_are_persisted_and_resend_rotates_the_code()
    {
        var account = await App.AccountAsync(verify: false);
        using var client = App.Client();
        var original = await App.Mail.WaitAsync("verification", account.Email);
        string wrong = original.Secret == "00000000" ? "11111111" : "00000000";

        for (int attempt = 0; attempt < 5; attempt++)
        {
            using var bad = await client.PostAsJsonAsync("/api/v1/auth/verify-email/confirm", new { email = account.Email, code = wrong });
            await TestApplication.ExpectAsync(bad, HttpStatusCode.BadRequest);
        }

        using var exhausted = await client.PostAsJsonAsync("/api/v1/auth/verify-email/confirm", new { email = account.Email, code = original.Secret });
        await TestApplication.ExpectAsync(exhausted, HttpStatusCode.BadRequest);

        await App.WithDbAsync(async db =>
        {
            Assert.Equal(5, (await db.EmailVerifications.SingleAsync(item => item.UserId == account.Id)).FailedAttempts);
            await App.ExpireEmailCooldownAsync(db, account.Id, EmailPurpose.Verification);
        });

        using var resend = await client.PostAsJsonAsync("/api/v1/auth/verify-email/resend", new { email = account.Email });
        await TestApplication.ExpectAsync(resend, HttpStatusCode.Accepted);
        var next = await App.Mail.WaitAsync("verification", account.Email, original.Secret);

        using var verified = await client.PostAsJsonAsync("/api/v1/auth/verify-email/confirm", new { email = account.Email, code = next.Secret });
        await TestApplication.ExpectAsync(verified, HttpStatusCode.NoContent);

        using var replay = await client.PostAsJsonAsync("/api/v1/auth/verify-email/confirm", new { email = account.Email, code = next.Secret });
        await TestApplication.ExpectAsync(replay, HttpStatusCode.BadRequest);
    }

    [Fact]
    public async Task Password_change_accepts_eight_characters_and_revokes_sessions_and_pending_flows()
    {
        var account = await App.AccountAsync();
        using var client = App.Client(account.Token);

        using var pending = await client.PostAsJsonAsync("/api/v1/me/email-change", new { email = "new_" + account.Email, password = account.Password });
        await TestApplication.ExpectAsync(pending, HttpStatusCode.OK);

        using var changed = await client.PostAsJsonAsync("/api/v1/me/password", new { current_password = account.Password, new_password = "new-pass" });
        await TestApplication.ExpectAsync(changed, HttpStatusCode.OK);

        var recovery = (await changed.Content.ReadFromJsonAsync<RecoveryCodeResponse>(TestApplication.JsonOptions))!;
        Assert.NotEqual(account.RecoveryCode, recovery.RecoveryCode);

        using var revoked = await client.GetAsync("/api/v1/me");
        await TestApplication.ExpectAsync(revoked, HttpStatusCode.Unauthorized);

        await App.WithDbAsync(async db =>
        {
            Assert.False(await db.IdSessions.AnyAsync(item => item.UserId == account.Id));
            Assert.False(await db.EmailChanges.AnyAsync(item => item.UserId == account.Id));
            Assert.Equal(2, (await db.Users.SingleAsync(item => item.Id == account.Id)).SecurityGeneration);
        });

        using var anonymous = App.Client();
        using var old = await anonymous.PostAsJsonAsync("/api/v1/auth/login", new { login = account.Username, password = account.Password });
        await TestApplication.ExpectAsync(old, HttpStatusCode.Unauthorized);

        using var fresh = await anonymous.PostAsJsonAsync("/api/v1/auth/login", new { login = account.Username, password = "new-pass" });
        await TestApplication.ExpectAsync(fresh, HttpStatusCode.OK);
    }

    [Fact]
    public async Task Recovery_codes_are_single_use_and_replaced_atomically()
    {
        var account = await App.AccountAsync(verify: false);
        using var client = App.Client();

        using var recovered = await client.PostAsJsonAsync("/api/v1/auth/recover", new { username = account.Username, recovery_code = account.RecoveryCode, new_password = "recovery-password" });
        await TestApplication.ExpectAsync(recovered, HttpStatusCode.OK);

        var replacement = (await recovered.Content.ReadFromJsonAsync<RecoveryCodeResponse>(TestApplication.JsonOptions))!;
        Assert.NotEqual(account.RecoveryCode, replacement.RecoveryCode);

        using var replay = await client.PostAsJsonAsync("/api/v1/auth/recover", new { username = account.Username, recovery_code = account.RecoveryCode, new_password = "attacker-password" });
        await TestApplication.ExpectAsync(replay, HttpStatusCode.BadRequest);

        using var stale = App.Client(account.Token);
        using var revoked = await stale.GetAsync("/api/v1/me");
        await TestApplication.ExpectAsync(revoked, HttpStatusCode.Unauthorized);

        await App.WithDbAsync(async db =>
        {
            var user = await db.Users.SingleAsync(item => item.Id == account.Id);
            Assert.False(user.EmailVerified);
            Assert.True(Secrets.Matches(replacement.RecoveryCode, user.RecoveryCodeHash!));
        });
    }

    [Fact]
    public async Task Recovery_code_regeneration_requires_password_and_keeps_the_session()
    {
        var account = await App.AccountAsync();
        using var client = App.Client(account.Token);

        using var wrong = await client.PostAsJsonAsync("/api/v1/me/recovery-code/regenerate", new { password = "wrong-password" });
        await TestApplication.ExpectAsync(wrong, HttpStatusCode.Unauthorized);

        using var regenerated = await client.PostAsJsonAsync("/api/v1/me/recovery-code/regenerate", new { password = account.Password });
        await TestApplication.ExpectAsync(regenerated, HttpStatusCode.OK);
        var replacement = (await regenerated.Content.ReadFromJsonAsync<RecoveryCodeResponse>(TestApplication.JsonOptions))!;

        using var me = await client.GetAsync("/api/v1/me");
        await TestApplication.ExpectAsync(me, HttpStatusCode.OK);

        await App.WithDbAsync(async db =>
        {
            var user = await db.Users.SingleAsync(item => item.Id == account.Id);
            Assert.True(Secrets.Matches(replacement.RecoveryCode, user.RecoveryCodeHash!));
            Assert.False(Secrets.Matches(account.RecoveryCode, user.RecoveryCodeHash!));
        });
    }

    [Fact]
    public async Task Email_reset_requests_are_generic_and_tokens_expire_and_are_single_use()
    {
        var account = await App.AccountAsync();
        using var client = App.Client();

        using var request = await client.PostAsJsonAsync("/api/v1/auth/password-reset/request", new { login = account.Username });
        using var unknown = await client.PostAsJsonAsync("/api/v1/auth/password-reset/request", new { login = "unknown_" + Guid.NewGuid().ToString("N")[..8] });

        await TestApplication.ExpectAsync(request, HttpStatusCode.Accepted);
        await TestApplication.ExpectAsync(unknown, HttpStatusCode.Accepted);
        Assert.Equal(await request.Content.ReadAsStringAsync(), await unknown.Content.ReadAsStringAsync());

        var first = await App.Mail.WaitAsync("reset", account.Email);

        await App.WithDbAsync(db => db.AccountTokens.Where(item => item.UserId == account.Id)
            .ExecuteUpdateAsync(setters => setters.SetProperty(item => item.ExpiresAt, DateTimeOffset.UtcNow.AddSeconds(-1))));

        using var expired = await client.PostAsJsonAsync("/api/v1/auth/password-reset/confirm", new { token = first.Secret, new_password = "reset-password" });
        await TestApplication.ExpectAsync(expired, HttpStatusCode.BadRequest);

        await App.WithDbAsync(db => App.ExpireEmailCooldownAsync(db, account.Id, EmailPurpose.PasswordReset));
        using var again = await client.PostAsJsonAsync("/api/v1/auth/password-reset/request", new { login = account.Email });
        await TestApplication.ExpectAsync(again, HttpStatusCode.Accepted);
        var second = await App.Mail.WaitAsync("reset", account.Email, first.Secret);

        using var reset = await client.PostAsJsonAsync("/api/v1/auth/password-reset/confirm", new { token = second.Secret, new_password = "reset-password" });
        await TestApplication.ExpectAsync(reset, HttpStatusCode.OK);

        using var replay = await client.PostAsJsonAsync("/api/v1/auth/password-reset/confirm", new { token = second.Secret, new_password = "another-password" });
        await TestApplication.ExpectAsync(replay, HttpStatusCode.BadRequest);

        using var oldClient = App.Client(account.Token);
        using var revoked = await oldClient.GetAsync("/api/v1/me");
        await TestApplication.ExpectAsync(revoked, HttpStatusCode.Unauthorized);
    }

    [Fact]
    public async Task Reset_requests_share_the_email_cooldown_and_hourly_budget_and_keep_the_outstanding_token()
    {
        var account = await App.AccountAsync();

        Task Request() => App.WithServiceAsync<PasswordService>(service =>
            service.ProcessResetRequestAsync(account.Username, CancellationToken.None));

        Task<byte[]> CurrentToken() => App.WithServiceAsync<IdDbContext, byte[]>(async db =>
            (await db.AccountTokens.SingleAsync(item => item.UserId == account.Id)).SecretHash);

        int Sent() => App.Mail.Messages.Count(item => item.Kind == "reset" && item.Address == account.Email);

        await Request();
        var first = await CurrentToken();
        Assert.Equal(1, Sent());

        // Within the cooldown: no mail, and the emailed token stays valid.
        await Request();
        Assert.Equal(1, Sent());
        Assert.Equal(first, await CurrentToken());

        // Hourly budget exhausted: still nothing, even after the cooldown.
        await App.WithDbAsync(db => db.EmailSendLimits
            .Where(item => item.UserId == account.Id && item.Purpose == EmailPurpose.PasswordReset)
            .ExecuteUpdateAsync(setters => setters
                .SetProperty(item => item.SendCount, EmailSendLimits.MaxSendsPerWindow)
                .SetProperty(item => item.NextSendAt, DateTimeOffset.UtcNow.AddSeconds(-1))));

        await Request();
        Assert.Equal(1, Sent());
        Assert.Equal(first, await CurrentToken());

        // A new window starts a fresh budget.
        await App.WithDbAsync(db => db.EmailSendLimits
            .Where(item => item.UserId == account.Id && item.Purpose == EmailPurpose.PasswordReset)
            .ExecuteUpdateAsync(setters => setters.SetProperty(item => item.WindowStartedAt, DateTimeOffset.UtcNow.AddHours(-2))));

        await Request();
        Assert.Equal(2, Sent());
        Assert.NotEqual(first, await CurrentToken());
    }

    [Fact]
    public async Task Email_change_requests_are_rate_limited_per_account()
    {
        var account = await App.AccountAsync();
        using var client = App.Client(account.Token);

        using var first = await client.PostAsJsonAsync("/api/v1/me/email-change", new { email = "first_" + account.Email, password = account.Password });
        await TestApplication.ExpectAsync(first, HttpStatusCode.OK);

        using var second = await client.PostAsJsonAsync("/api/v1/me/email-change", new { email = "second_" + account.Email, password = account.Password });
        await TestApplication.ExpectAsync(second, (HttpStatusCode)429);

        Assert.Contains("email_rate_limited", await second.Content.ReadAsStringAsync());
        Assert.DoesNotContain(App.Mail.Messages, item => item.Address == "second_" + account.Email);

        // The rejected request leaves the first pending change in place.
        await App.WithDbAsync(async db => Assert.Equal("first_" + account.Email,
            (await db.EmailChanges.SingleAsync(item => item.UserId == account.Id)).Email));

        await App.WithDbAsync(db => App.ExpireEmailCooldownAsync(db, account.Id, EmailPurpose.EmailChange));

        using var third = await client.PostAsJsonAsync("/api/v1/me/email-change", new { email = "third_" + account.Email, password = account.Password });
        await TestApplication.ExpectAsync(third, HttpStatusCode.OK);
    }

    [Fact]
    public async Task Email_change_keeps_the_old_address_until_confirmation_and_reserves_the_new_one()
    {
        var account = await App.AccountAsync();
        using var client = App.Client(account.Token);
        string address = "new_" + account.Email;

        using var change = await client.PostAsJsonAsync("/api/v1/me/email-change", new { email = address, password = account.Password });
        await TestApplication.ExpectAsync(change, HttpStatusCode.OK);

        var mail = await App.Mail.WaitAsync("email-change", address);
        Assert.Contains(App.Mail.Messages, item => item.Kind == "email-notice" && item.Address == account.Email);

        using var before = await client.GetAsync("/api/v1/me");
        var profile = (await before.Content.ReadFromJsonAsync<MeResponse>(TestApplication.JsonOptions))!;
        Assert.Equal(account.Email, profile.Email);

        using var anonymous = App.Client();
        using var conflict = await anonymous.PostAsJsonAsync("/api/v1/auth/register", new { username = "reserved_" + Guid.NewGuid().ToString("N")[..8], email = address, password = account.Password });
        await TestApplication.ExpectAsync(conflict, HttpStatusCode.Conflict);

        using var confirm = await anonymous.PostAsJsonAsync("/api/v1/auth/email-change/confirm", new { token = mail.Secret });
        await TestApplication.ExpectAsync(confirm, HttpStatusCode.NoContent);

        using var after = await client.GetAsync("/api/v1/me");
        var updated = (await after.Content.ReadFromJsonAsync<MeResponse>(TestApplication.JsonOptions))!;
        Assert.Equal(address, updated.Email);
        Assert.True(updated.EmailVerified);
        Assert.Equal(profile.ProfileVersion, updated.ProfileVersion);

        using var replay = await anonymous.PostAsJsonAsync("/api/v1/auth/email-change/confirm", new { token = mail.Secret });
        await TestApplication.ExpectAsync(replay, HttpStatusCode.BadRequest);
    }

    [Fact]
    public async Task Deletion_erases_account_data_revokes_access_and_reserves_the_name()
    {
        var account = await App.AccountAsync();
        using var client = App.Client(account.Token);

        using var wrong = new HttpRequestMessage(HttpMethod.Delete, "/api/v1/me") { Content = JsonContent.Create(new { password = "wrong-password" }) };
        using var denied = await client.SendAsync(wrong);
        await TestApplication.ExpectAsync(denied, HttpStatusCode.Unauthorized);

        using var request = new HttpRequestMessage(HttpMethod.Delete, "/api/v1/me") { Content = JsonContent.Create(new { password = account.Password }) };
        using var deleted = await client.SendAsync(request);
        await TestApplication.ExpectAsync(deleted, HttpStatusCode.NoContent);

        using var noAccess = await client.GetAsync("/api/v1/me");
        await TestApplication.ExpectAsync(noAccess, HttpStatusCode.Unauthorized);

        await App.WithDbAsync(async db =>
        {
            var user = await db.Users.SingleAsync(item => item.Id == account.Id);
            Assert.Equal("deleted", user.State);
            Assert.Null(user.Username);
            Assert.Null(user.DisplayName);
            Assert.Null(user.Email);
            Assert.Null(user.PasswordHash);
            Assert.Null(user.RecoveryCodeHash);

            Assert.False(await db.IdSessions.AnyAsync(item => item.UserId == account.Id));
            var reserved = await db.ReservedUsernames.SingleAsync(item => item.Username == account.Username);
            Assert.InRange(reserved.ReservedAt.AddMonths(3), DateTimeOffset.UtcNow.AddMonths(3).AddMinutes(-1), DateTimeOffset.UtcNow.AddMonths(3).AddMinutes(1));
        });

        var result = await App.WithServiceAsync<Binguschat.Id.Administration.AdminService, Binguschat.Id.Models.Outcome<bool>>(
            service => service.UpdateAccessAsync(account.Id, "active", CancellationToken.None));
        Assert.NotNull(result.Error);
    }

    [Fact]
    public async Task SMTP_failure_does_not_rollback_registration_or_prevent_username_login()
    {
        App.Mail.AcceptDelivery = false;

        try
        {
            var account = await App.AccountAsync(verify: false);
            using var client = App.Client(account.Token);

            using var me = await client.GetAsync("/api/v1/me");
            await TestApplication.ExpectAsync(me, HttpStatusCode.OK);

            Assert.DoesNotContain(App.Mail.Messages, item => item.Address == account.Email);
        }
        finally { App.Mail.AcceptDelivery = true; }
    }
}
