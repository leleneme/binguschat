// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Net;
using System.Net.Http.Headers;
using System.Net.Http.Json;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;
using Binguschat.Id.Database;
using Binguschat.Id.Models;
using Binguschat.Id.Models.Responses;
using Binguschat.Id.Services.Core;
using Binguschat.Id.Services.Domain;
using Microsoft.EntityFrameworkCore;
using Xunit;

namespace Binguschat.Id.Tests;

public sealed class AdmissionTests
{
    private static TestApplication App => TestProgram.App;

    private static byte[] Decode(string value) => System.Buffers.Text.Base64Url.DecodeFromChars(value);

    [Fact]
    public async Task Proof_signature_matches_discovery_and_only_contains_bound_public_claims()
    {
        var account = await App.AccountAsync();
        using var client = App.Client(account.Token);
        const string guild = "https://guild.test:8443";
        string challenge = Secrets.Generate();

        using var response = await client.PostAsJsonAsync("/api/v1/auth/guild-admission", new { guild, challenge });
        await TestApplication.ExpectAsync(response, HttpStatusCode.OK);

        Assert.Contains("no-store", response.Headers.CacheControl!.ToString());
        var proof = (await response.Content.ReadFromJsonAsync<GuildAdmissionResponse>(TestApplication.JsonOptions))!.Proof;
        var parts = proof.Split('.');
        Assert.Equal(3, parts.Length);

        using var header = JsonDocument.Parse(Decode(parts[0]));
        using var payload = JsonDocument.Parse(Decode(parts[1]));
        var claims = payload.RootElement;
        Assert.Equal("Ed25519", header.RootElement.GetProperty("alg").GetString());
        Assert.Equal("binguschat-guild-admission+jwt", header.RootElement.GetProperty("typ").GetString());

        using var discoveryResponse = await client.GetAsync("/.well-known/binguschat-id");
        await TestApplication.ExpectAsync(discoveryResponse, HttpStatusCode.OK);
        var discovery = (await discoveryResponse.Content.ReadFromJsonAsync<DiscoveryResponse>(TestApplication.JsonOptions))!;

        var jwk = Assert.Single(discovery.Keys);
        Assert.Equal(jwk.Kid, header.RootElement.GetProperty("kid").GetString());
        Assert.Equal("OKP", jwk.Kty);
        Assert.Equal("Ed25519", jwk.Alg);

        var publicKey = NSec.Cryptography.PublicKey.Import(NSec.Cryptography.SignatureAlgorithm.Ed25519,
            Decode(jwk.X), NSec.Cryptography.KeyBlobFormat.RawPublicKey);
        var input = Encoding.ASCII.GetBytes(parts[0] + "." + parts[1]);
        var signature = Decode(parts[2]);
        Assert.True(NSec.Cryptography.SignatureAlgorithm.Ed25519.Verify(publicKey, input, signature));

        input[^1] ^= 1;
        Assert.False(NSec.Cryptography.SignatureAlgorithm.Ed25519.Verify(publicKey, input, signature));

        Assert.Equal(App.Config.Issuer, claims.GetProperty("iss").GetString());
        Assert.Equal(account.Id.ToString(), claims.GetProperty("sub").GetString());
        Assert.Equal(guild, claims.GetProperty("aud").GetString());
        Assert.Equal(challenge, claims.GetProperty("challenge").GetString());
        Assert.Equal(300, claims.GetProperty("exp").GetInt64() - claims.GetProperty("iat").GetInt64());
        Assert.InRange(claims.GetProperty("iat").GetInt64(), DateTimeOffset.UtcNow.AddMinutes(-1).ToUnixTimeSeconds(), DateTimeOffset.UtcNow.ToUnixTimeSeconds());
        Assert.Equal(1, claims.GetProperty("security_generation").GetInt64());
        Assert.Equal(account.Username, claims.GetProperty("profile").GetProperty("username").GetString());
        Assert.False(claims.GetProperty("profile").TryGetProperty("email", out _));

        Assert.DoesNotContain(account.Token, Encoding.UTF8.GetString(Decode(parts[1])));
        Assert.DoesNotContain(account.Email, Encoding.UTF8.GetString(Decode(parts[1])));
    }

    [Theory]
    [InlineData("http://guild.test")]
    [InlineData("https://GUILD.test")]
    [InlineData("https://guild.test/")]
    [InlineData("https://guild.test:443")]
    [InlineData("https://guild.test/path")]
    [InlineData("https://user@guild.test")]
    [InlineData("https://guild.test?query=yes")]
    public async Task Noncanonical_destinations_are_rejected(string guild)
    {
        var account = await App.AccountAsync();
        using var client = App.Client(account.Token);

        using var response = await client.PostAsJsonAsync("/api/v1/auth/guild-admission", new { guild, challenge = Secrets.Generate() });
        await TestApplication.ExpectAsync(response, HttpStatusCode.UnprocessableEntity);
    }

    [Fact]
    public async Task Destination_policy_blocks_win_and_denial_does_not_renew_activity()
    {
        var account = await App.AccountAsync();
        using var client = App.Client(account.Token);
        var expiry = DateTimeOffset.UtcNow.AddDays(1);

        await App.WithDbAsync(db => db.IdSessions.Where(item => item.Id == account.SessionId)
            .ExecuteUpdateAsync(setters => setters.SetProperty(item => item.ExpiresAt, expiry)));

        var policy = App.Config.GuildAdmission;
        try
        {
            policy.Mode = "allowlist";
            policy.AllowedGuilds.Add("https://allowed.test");
            policy.BlockedGuilds.Add("https://allowed.test");

            using var blocked = await client.PostAsJsonAsync("/api/v1/auth/guild-admission", new { guild = "https://allowed.test", challenge = Secrets.Generate() });
            await TestApplication.ExpectAsync(blocked, HttpStatusCode.Forbidden);

            using var unknown = await client.PostAsJsonAsync("/api/v1/auth/guild-admission", new { guild = "https://elsewhere.test", challenge = Secrets.Generate() });
            await TestApplication.ExpectAsync(unknown, HttpStatusCode.Forbidden);

            await App.WithDbAsync(async db => Assert.Equal(expiry, (await db.IdSessions.SingleAsync(item => item.Id == account.SessionId)).ExpiresAt));

            policy.BlockedGuilds.Clear();
            using var allowed = await client.PostAsJsonAsync("/api/v1/auth/guild-admission", new { guild = "https://allowed.test", challenge = Secrets.Generate() });
            await TestApplication.ExpectAsync(allowed, HttpStatusCode.OK);

            policy.Enabled = false;
            using var disabled = await client.PostAsJsonAsync("/api/v1/auth/guild-admission", new { guild = "https://allowed.test", challenge = Secrets.Generate() });
            await TestApplication.ExpectAsync(disabled, HttpStatusCode.Forbidden);
        }
        finally
        {
            policy.Mode = "open";
            policy.Enabled = true;
            policy.AllowedGuilds.Clear();
            policy.BlockedGuilds.Clear();
        }
    }

    [Fact]
    public async Task Suspension_revokes_ID_access_and_unsuspension_does_not_resurrect_it()
    {
        var account = await App.AccountAsync();

        var result = await App.WithServiceAsync<Binguschat.Id.Administration.AdminService, Outcome<bool>>(
            service => service.UpdateAccessAsync(account.Id, "suspended", CancellationToken.None));
        Assert.Null(result.Error);

        using var client = App.Client(account.Token);
        using var suspended = await client.GetAsync("/api/v1/me");
        await TestApplication.ExpectAsync(suspended, HttpStatusCode.Unauthorized);

        await App.WithServiceAsync<Binguschat.Id.Administration.AdminService, Outcome<bool>>(
            service => service.UpdateAccessAsync(account.Id, "active", CancellationToken.None));

        using var stillRevoked = await client.GetAsync("/api/v1/me");
        await TestApplication.ExpectAsync(stillRevoked, HttpStatusCode.Unauthorized);

        using var login = await client.PostAsJsonAsync("/api/v1/auth/login", new { login = account.Username, password = account.Password });
        await TestApplication.ExpectAsync(login, HttpStatusCode.OK);
    }
}
