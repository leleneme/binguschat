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

public sealed class AccountTests
{
    private static TestApplication App => TestProgram.App;

    [Fact]
    public async Task Registration_verification_login_and_profile_are_connected()
    {
        var account = await App.AccountAsync();
        using var client = App.Client(account.Token);

        using var response = await client.GetAsync("/api/v1/me");
        await TestApplication.ExpectAsync(response, HttpStatusCode.OK);

        var me = (await response.Content.ReadFromJsonAsync<MeResponse>(TestApplication.JsonOptions))!;
        Assert.Equal(account.Id, me.Id);
        Assert.True(me.EmailVerified);
        Assert.False(me.ActivationPending);
        Assert.Equal(account.SessionId, me.SessionId);
    }

    [Theory]
    [InlineData(7, HttpStatusCode.UnprocessableEntity)]
    [InlineData(8, HttpStatusCode.Created)]
    public async Task Registration_enforces_the_password_boundary(int length, HttpStatusCode expected)
    {
        using var client = App.Client();
        var username = "boundary_" + Guid.NewGuid().ToString("N")[..10];

        using var response = await client.PostAsJsonAsync("/api/v1/auth/register", new
        {
            username,
            email = username + "@example.test",
            password = new string('a', length)
        });
        await TestApplication.ExpectAsync(response, expected);
    }

    [Fact]
    public async Task Unverified_accounts_can_login_by_username_but_not_email_or_join_guilds()
    {
        var account = await App.AccountAsync(verify: false);
        using var client = App.Client(account.Token);

        using var byEmail = await client.PostAsJsonAsync("/api/v1/auth/login", new { login = account.Email, password = account.Password });
        await TestApplication.ExpectAsync(byEmail, HttpStatusCode.Unauthorized);

        using var admission = await client.PostAsJsonAsync("/api/v1/auth/guild-admission", new { guild = "https://guild.test", challenge = Secrets.Generate() });
        await TestApplication.ExpectAsync(admission, HttpStatusCode.Forbidden);
    }

    [Fact]
    public async Task Username_and_email_conflicts_have_the_same_generic_response()
    {
        var account = await App.AccountAsync();
        using var client = App.Client();

        using var username = await client.PostAsJsonAsync("/api/v1/auth/register", new
        {
            username = account.Username.ToUpperInvariant(),
            email = "other_" + account.Email,
            password = account.Password
        });

        using var email = await client.PostAsJsonAsync("/api/v1/auth/register", new
        {
            username = "other_" + Guid.NewGuid().ToString("N")[..10],
            email = account.Email.ToUpperInvariant(),
            password = account.Password
        });

        await TestApplication.ExpectAsync(username, HttpStatusCode.Conflict);
        await TestApplication.ExpectAsync(email, HttpStatusCode.Conflict);
        Assert.Equal(await username.Content.ReadAsStringAsync(), await email.Content.ReadAsStringAsync());
    }

    [Fact]
    public async Task Bad_password_and_unknown_account_are_indistinguishable()
    {
        var account = await App.AccountAsync();
        using var client = App.Client();

        using var bad = await client.PostAsJsonAsync("/api/v1/auth/login", new { login = account.Username, password = "wrong-password" });
        using var missing = await client.PostAsJsonAsync("/api/v1/auth/login", new { login = "missing_" + Guid.NewGuid().ToString("N")[..10], password = "wrong-password" });

        await TestApplication.ExpectAsync(bad, HttpStatusCode.Unauthorized);
        await TestApplication.ExpectAsync(missing, HttpStatusCode.Unauthorized);
        Assert.Equal(await bad.Content.ReadAsStringAsync(), await missing.Content.ReadAsStringAsync());
    }

    [Fact]
    public async Task Profile_versions_only_increment_when_public_data_changes()
    {
        var account = await App.AccountAsync();
        using var client = App.Client(account.Token);

        using var first = await client.PatchAsJsonAsync("/api/v1/me", new { display_name = "Updated", bio = "Example" });
        await TestApplication.ExpectAsync(first, HttpStatusCode.OK);
        var changed = (await first.Content.ReadFromJsonAsync<ProfileResponse>(TestApplication.JsonOptions))!;

        using var second = await client.PatchAsJsonAsync("/api/v1/me", new { display_name = "Updated", bio = "Example" });
        await TestApplication.ExpectAsync(second, HttpStatusCode.OK);
        var unchanged = (await second.Content.ReadFromJsonAsync<ProfileResponse>(TestApplication.JsonOptions))!;

        Assert.Equal(2, changed.ProfileVersion);
        Assert.Equal(changed, unchanged);

        using var invalid = await client.PatchAsJsonAsync("/api/v1/me", new { display_name = " ", bio = new string('x', 301) });
        await TestApplication.ExpectAsync(invalid, HttpStatusCode.UnprocessableEntity);
    }

    [Fact]
    public async Task Rename_normalizes_reserves_and_enforces_cooldown_without_revoking_sessions()
    {
        var account = await App.AccountAsync();
        using var client = App.Client(account.Token);
        string username = "renamed_" + Guid.NewGuid().ToString("N")[..12];

        using var rename = await client.PatchAsJsonAsync("/api/v1/me/username", new { username = username.ToUpperInvariant(), password = account.Password });
        await TestApplication.ExpectAsync(rename, HttpStatusCode.OK);

        var profile = (await rename.Content.ReadFromJsonAsync<ProfileResponse>(TestApplication.JsonOptions))!;
        Assert.Equal(username, profile.Username);
        Assert.Equal(account.Username, profile.DisplayName);

        using var noop = await client.PatchAsJsonAsync("/api/v1/me/username", new { username, password = account.Password });
        await TestApplication.ExpectAsync(noop, HttpStatusCode.OK);

        using var cooldown = await client.PatchAsJsonAsync("/api/v1/me/username", new { username = "another_name", password = account.Password });
        await TestApplication.ExpectAsync(cooldown, HttpStatusCode.Conflict);
        Assert.Contains("username_cooldown", await cooldown.Content.ReadAsStringAsync());

        using var anonymous = App.Client();

        using var reserved = await anonymous.PostAsJsonAsync("/api/v1/auth/register", new
        {
            username = account.Username,
            email = "replacement_" + account.Email,
            password = account.Password
        });
        await TestApplication.ExpectAsync(reserved, HttpStatusCode.Conflict);

        await App.WithDbAsync(db => db.ReservedUsernames.Where(item => item.Username == account.Username)
            .ExecuteUpdateAsync(setters => setters.SetProperty(item => item.ReservedAt, DateTimeOffset.UtcNow.AddMonths(-3).AddDays(-1))));

        using var reclaimed = await anonymous.PostAsJsonAsync("/api/v1/auth/register", new
        {
            username = account.Username,
            email = "replacement_" + account.Email,
            password = account.Password
        });
        await TestApplication.ExpectAsync(reclaimed, HttpStatusCode.Created);

        var replacement = (await reclaimed.Content.ReadFromJsonAsync<RegistrationResponse>(TestApplication.JsonOptions))!;
        Assert.NotEqual(account.Id, replacement.Account.Id);

        using var me = await client.GetAsync("/api/v1/me");
        await TestApplication.ExpectAsync(me, HttpStatusCode.OK);
    }

    [Fact]
    public async Task Sessions_are_private_and_can_be_revoked_individually()
    {
        var account = await App.AccountAsync();
        var stranger = await App.AccountAsync();
        using var owner = App.Client(account.Token);
        using var other = App.Client(stranger.Token);

        using var list = await owner.GetAsync("/api/v1/me/sessions");
        await TestApplication.ExpectAsync(list, HttpStatusCode.OK);

        string json = await list.Content.ReadAsStringAsync();
        Assert.DoesNotContain(account.Token, json);
        Assert.DoesNotContain("secret", json);
        var sessions = JsonSerializer.Deserialize<List<SessionResponse>>(json, TestApplication.JsonOptions)!;
        Assert.True(Assert.Single(sessions).Current);

        using var foreign = await owner.DeleteAsync($"/api/v1/me/sessions/{stranger.SessionId}");
        await TestApplication.ExpectAsync(foreign, HttpStatusCode.NoContent);

        using var unaffected = await other.GetAsync("/api/v1/me");
        await TestApplication.ExpectAsync(unaffected, HttpStatusCode.OK);

        using var logout = await owner.PostAsync("/api/v1/auth/logout", null);
        await TestApplication.ExpectAsync(logout, HttpStatusCode.NoContent);

        using var revoked = await owner.GetAsync("/api/v1/me");
        await TestApplication.ExpectAsync(revoked, HttpStatusCode.Unauthorized);
    }

    [Fact]
    public async Task Activity_extends_inactivity_but_never_resurrects_expired_sessions()
    {
        var account = await App.AccountAsync();
        using var client = App.Client(account.Token);

        await App.WithDbAsync(db => db.IdSessions.Where(item => item.Id == account.SessionId)
            .ExecuteUpdateAsync(setters => setters.SetProperty(item => item.ExpiresAt, DateTimeOffset.UtcNow.AddHours(1))));

        using var active = await client.GetAsync("/api/v1/me");
        await TestApplication.ExpectAsync(active, HttpStatusCode.OK);

        var me = (await active.Content.ReadFromJsonAsync<MeResponse>(TestApplication.JsonOptions))!;
        Assert.InRange(me.ExpiresAt, DateTimeOffset.UtcNow.AddDays(29), DateTimeOffset.UtcNow.AddDays(31));

        await App.WithDbAsync(db => db.IdSessions.Where(item => item.Id == account.SessionId)
            .ExecuteUpdateAsync(setters => setters.SetProperty(item => item.ExpiresAt, DateTimeOffset.UtcNow.AddSeconds(-1))));

        using var expired = await client.GetAsync("/api/v1/me");
        await TestApplication.ExpectAsync(expired, HttpStatusCode.Unauthorized);
    }

    [Theory]
    [InlineData("{", "application/json", HttpStatusCode.BadRequest)]
    [InlineData("{\"login\":\"first\",\"login\":\"second\",\"password\":\"password\"}", "application/json", HttpStatusCode.BadRequest)]
    [InlineData("{\"login\":\"first\",\"password\":\"password\",\"extra\":true}", "application/json", HttpStatusCode.BadRequest)]
    [InlineData("{}", "text/plain", HttpStatusCode.UnsupportedMediaType)]
    public async Task Http_contract_rejects_malformed_ambiguous_or_unsupported_input(string body, string type, HttpStatusCode expected)
    {
        using var client = App.Client();
        using var response = await client.PostAsync("/api/v1/auth/login", new StringContent(body, Encoding.UTF8, type));
        await TestApplication.ExpectAsync(response, expected);
    }

    [Fact]
    public async Task Logout_all_requires_password_and_revokes_other_device_sessions()
    {
        var account = await App.AccountAsync();
        using var client = App.Client(account.Token);

        using var secondLogin = await client.PostAsJsonAsync("/api/v1/auth/login", new { login = account.Username, password = account.Password });
        await TestApplication.ExpectAsync(secondLogin, HttpStatusCode.OK);

        var session = (await secondLogin.Content.ReadFromJsonAsync<LoginResponse>(TestApplication.JsonOptions))!;
        using var second = App.Client(session.Token);

        using var rejected = await client.PostAsJsonAsync("/api/v1/auth/logout-all", new { password = "wrong-password" });
        await TestApplication.ExpectAsync(rejected, HttpStatusCode.Unauthorized);

        using var before = await second.GetAsync("/api/v1/me");
        await TestApplication.ExpectAsync(before, HttpStatusCode.OK);

        using var logout = await client.PostAsJsonAsync("/api/v1/auth/logout-all", new { password = account.Password });
        await TestApplication.ExpectAsync(logout, HttpStatusCode.NoContent);

        using var revoked = await second.GetAsync("/api/v1/me");
        await TestApplication.ExpectAsync(revoked, HttpStatusCode.Unauthorized);
        using var current = await client.GetAsync("/api/v1/me");
        await TestApplication.ExpectAsync(current, HttpStatusCode.Unauthorized);

        await App.WithDbAsync(async db => Assert.Equal(2, (await db.Users.SingleAsync(user => user.Id == account.Id)).SecurityGeneration));
    }
}
