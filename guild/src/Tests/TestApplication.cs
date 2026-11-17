// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Net;
using System.Net.Http.Headers;
using System.Net.Http.Json;
using System.Reflection;
using System.Text.Json;
using Binguschat.Guild.Configuration;
using Binguschat.Guild.Database;
using Binguschat.Guild.Database.Models;
using Binguschat.Guild.Models.Responses;
using Binguschat.Guild.Services.Core;
using Microsoft.AspNetCore.TestHost;
using Microsoft.EntityFrameworkCore;
using Microsoft.Extensions.DependencyInjection.Extensions;
using Npgsql;
using Xunit;

namespace Binguschat.Guild.Tests;

/// <summary>
/// The real guild application on a throwaway PostgreSQL database, with real migrations.
/// Only issuer discovery's network access is replaced, by <see cref="FakeIssuers"/>.
/// </summary>
public sealed class TestApplication : IAsyncDisposable
{
    public const string Origin = "https://guild.test";

    // Override with GUILD_TEST_DATABASE; the default is the development Compose service.
    private const string DefaultServer = "Host=127.0.0.1;Port=5433;Username=postgres;Password=postgres;Database=postgres";

    public static readonly JsonSerializerOptions JsonOptions = new() { PropertyNamingPolicy = JsonNamingPolicy.SnakeCaseLower };

    private readonly string server;
    private readonly string database = $"binguschat_guild_test_{Guid.NewGuid():N}";

    private TestApplication(string server)
    {
        this.server = server;
    }

    public const long MaxUploadBytes = 64 * 1024;

    // A private, throwaway directory for uploaded files, removed with the test database.
    public string AttachmentDirectory { get; } = Path.Combine(Path.GetTempPath(), $"binguschat-guild-tests-{Guid.NewGuid():N}");

    public WebApplication Application { get; private set; } = null!;
    public FakeIssuers Issuers { get; } = new();

    // Discovery's clock, so cache and refresh intervals can be passed without waiting.
    public TestClock DiscoveryClock { get; } = new();
    public AppConfig Config { get; private set; } = null!;

    public static async Task<TestApplication> StartAsync()
    {
        var fixture = new TestApplication(Environment.GetEnvironmentVariable("GUILD_TEST_DATABASE") ?? DefaultServer);
        await fixture.ExecuteOnServerAsync($"CREATE DATABASE \"{fixture.database}\"");

        try
        {
            await fixture.StartHostAsync();
            return fixture;
        }
        catch
        {
            await fixture.DisposeAsync();
            throw;
        }
    }

    private async Task StartHostAsync()
    {
        var connection = new NpgsqlConnectionStringBuilder(server) { Database = database };

        Config = new AppConfig
        {
            Origin = Origin,
            Guild = new GuildOptions { Name = "Test guild" },
            Database = new DatabaseOptions { ConnectionString = connection.ConnectionString },
            Attachments = new AttachmentOptions { Directory = AttachmentDirectory, MaxUploadBytes = MaxUploadBytes },
            Administration = new AdministrationOptions { Enabled = false }
        };

        var contentRoot = Assembly.GetExecutingAssembly().GetCustomAttributes<AssemblyMetadataAttribute>()
            .Single(item => item.Key == "TestContentRoot").Value!;

        Application = Program.CreateApplication(new WebApplicationOptions
        {
            Args = [],
            ContentRootPath = contentRoot,
            EnvironmentName = "Development"
        }, Config, builder =>
        {
            builder.WebHost.UseTestServer();

            builder.Services.RemoveAll<IssuerDiscovery>();
            builder.Services.AddSingleton(provider => new IssuerDiscovery(
                provider.GetRequiredService<IssuerPolicy>(), Issuers, DiscoveryClock,
                provider.GetRequiredService<ILogger<IssuerDiscovery>>()));
        });

        await Program.InitializeAsync(Application);
        await Application.StartAsync();
    }

    public HttpClient Client(string? token = null)
    {
        var client = Application.GetTestClient();
        client.BaseAddress = new Uri(Origin);

        if (token is not null)
        {
            client.DefaultRequestHeaders.Authorization = new AuthenticationHeaderValue("Bearer", token);
        }

        return client;
    }

    public async Task WithDbAsync(Func<GuildDbContext, Task> action)
    {
        await using var scope = Application.Services.CreateAsyncScope();
        await action(scope.ServiceProvider.GetRequiredService<GuildDbContext>());
    }

    public async Task<T> WithDbAsync<T>(Func<GuildDbContext, Task<T>> action)
    {
        await using var scope = Application.Services.CreateAsyncScope();
        return await action(scope.ServiceProvider.GetRequiredService<GuildDbContext>());
    }

    /// <summary>Records an identity as a member, as owner provisioning does before its first sign-in.</summary>
    public Task<Guid> AddMemberAsync(FakeIssuer issuer, Guid subject) => WithDbAsync(async db =>
    {
        var member = new Member { Issuer = issuer.Origin, Subject = subject };
        db.Members.Add(member);
        await db.SaveChangesAsync();
        return member.Id;
    });

    public async Task<string> ChallengeAsync()
    {
        using var client = Client();
        using var response = await client.PostAsync("/api/v1/auth/challenges", null);
        await ExpectAsync(response, HttpStatusCode.OK);

        return (await response.Content.ReadFromJsonAsync<ChallengeResponse>(JsonOptions))!.Challenge;
    }

    public async Task<HttpResponseMessage> CreateSessionAsync(string proof, string? invite = null)
    {
        using var client = Client();
        return await client.PostAsJsonAsync("/api/v1/auth/sessions", new { proof, invite });
    }

    public async Task<GuildSessionResponse> SignInAsync(FakeIssuer issuer, Guid subject, long generation = 0)
    {
        var proof = issuer.Proof(subject, await ChallengeAsync(), generation);
        using var response = await CreateSessionAsync(proof);
        await ExpectAsync(response, HttpStatusCode.Created);

        return (await response.Content.ReadFromJsonAsync<GuildSessionResponse>(JsonOptions))!;
    }

    private string? ownerToken;

    /// <summary>Forgets the owner's session (after a test revokes it); the next call signs the owner in again.</summary>
    public void ResetOwnerSession() => ownerToken = null;

    private FakeIssuer? ownerIssuer;
    private Guid ownerSubject;

    /// <summary>The guild owner's session, created on first use and again after <see cref="ResetOwnerSession"/>.</summary>
    public async Task<string> OwnerTokenAsync()
    {
        if (ownerToken is not null)
        {
            return ownerToken;
        }

        if (ownerIssuer is null)
        {
            ownerIssuer = Issuers.Create();
            ownerSubject = Guid.NewGuid();
            var memberId = await AddMemberAsync(ownerIssuer, ownerSubject);

            await WithDbAsync(db => db.GuildSettings.Where(guild => guild.Id == 1)
                .ExecuteUpdateAsync(setters => setters.SetProperty(guild => guild.OwnerMemberId, memberId)));
        }

        ownerToken = (await SignInAsync(ownerIssuer, ownerSubject)).Token;
        return ownerToken!;
    }

    /// <summary>Signs in a new identity through an invite created by the owner.</summary>
    public async Task<TestMember> JoinAsync(long generation = 0)
    {
        var issuer = Issuers.Create();
        var subject = Guid.NewGuid();
        var invite = await InviteAsync();

        using var response = await CreateSessionAsync(issuer.Proof(subject, await ChallengeAsync(), generation), invite);
        await ExpectAsync(response, HttpStatusCode.Created);

        var session = (await response.Content.ReadFromJsonAsync<GuildSessionResponse>(JsonOptions))!;
        return new TestMember(issuer, subject, session.MemberId, session.Token!);
    }

    public async Task<string> InviteAsync(int uses = 1)
    {
        using var owner = Client(await OwnerTokenAsync());
        using var response = await owner.PostAsJsonAsync("/api/v1/invites", new { max_uses = uses });
        await ExpectAsync(response, HttpStatusCode.OK);

        return (await response.Content.ReadFromJsonAsync<CreatedInviteResponse>(JsonOptions))!.Invite;
    }

    /// <summary>Creates a role as the owner. New roles always land below every existing custom role.</summary>
    public async Task<Guid> RoleAsync(string name, object? permissions = null)
    {
        using var owner = Client(await OwnerTokenAsync());
        using var response = await owner.PostAsJsonAsync("/api/v1/roles", new { name, permissions });
        await ExpectAsync(response, HttpStatusCode.OK);

        return (await response.Content.ReadFromJsonAsync<RoleResponse>(JsonOptions))!.Id;
    }

    /// <summary>Creates a channel as the owner.</summary>
    public async Task<Guid> ChannelAsync(string name, int slowmodeSeconds = 0)
    {
        using var owner = Client(await OwnerTokenAsync());
        using var response = await owner.PostAsJsonAsync("/api/v1/channels", new { name, slowmode_seconds = slowmodeSeconds });
        await ExpectAsync(response, HttpStatusCode.OK);

        return (await response.Content.ReadFromJsonAsync<ChannelResponse>(JsonOptions))!.Id;
    }

    /// <summary>Sets a role's override in a channel as the owner.</summary>
    public async Task OverrideAsync(Guid channelId, Guid roleId, object values)
    {
        using var owner = Client(await OwnerTokenAsync());
        using var response = await owner.PutAsJsonAsync($"/api/v1/channels/{channelId}/overrides/{roleId}", values);
        await ExpectAsync(response, HttpStatusCode.OK);
    }

    public async Task<HttpResponseMessage> SendAsync(
        string token, Guid channelId, string? content, Guid? clientMessageId = null, Guid[]? attachments = null)
    {
        using var client = Client(token);
        return await client.PostAsJsonAsync($"/api/v1/channels/{channelId}/messages",
            new { client_message_id = clientMessageId ?? Guid.NewGuid(), content, attachment_ids = attachments });
    }

    public async Task<HttpResponseMessage> UploadAsync(string token, byte[] content, string filename, string contentType = "image/png")
    {
        using var client = Client(token);
        using var body = new ByteArrayContent(content);
        body.Headers.ContentType = new MediaTypeHeaderValue(contentType);

        return await client.PostAsync($"/api/v1/attachments?filename={Uri.EscapeDataString(filename)}", body);
    }

    /// <summary>A minimal PNG header: signature and IHDR with the given size. Enough for type detection.</summary>
    public static byte[] Png(int width, int height)
    {
        var bytes = new List<byte> { 0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A, 0, 0, 0, 13 };
        bytes.AddRange("IHDR"u8.ToArray());
        bytes.AddRange(BitConverter.GetBytes(width).Reverse());
        bytes.AddRange(BitConverter.GetBytes(height).Reverse());
        bytes.AddRange(new byte[] { 8, 6, 0, 0, 0, 0, 0, 0, 0 });
        return [.. bytes];
    }

    public async Task AssignAsync(Guid memberId, params Guid[] roleIds)
    {
        using var owner = Client(await OwnerTokenAsync());
        using var response = await owner.PutAsJsonAsync($"/api/v1/members/{memberId}/roles", new { role_ids = roleIds });
        await ExpectAsync(response, HttpStatusCode.OK);
    }

    public static async Task ExpectAsync(HttpResponseMessage response, HttpStatusCode status, string? code = null)
    {
        var body = await response.Content.ReadAsStringAsync();
        Assert.True(response.StatusCode == status, $"Expected {(int)status}, got {(int)response.StatusCode}: {body}");

        if (code is not null)
        {
            Assert.Contains($"\"code\":\"{code}\"", body);
        }
    }

    private async Task ExecuteOnServerAsync(string sql)
    {
        await using var connection = new NpgsqlConnection(server);
        await connection.OpenAsync();

        await using var command = new NpgsqlCommand(sql, connection);
        await command.ExecuteNonQueryAsync();
    }

    public sealed record TestMember(FakeIssuer Issuer, Guid Subject, Guid Id, string Token);

    public sealed class TestClock : TimeProvider
    {
        public TimeSpan Offset { get; set; }

        public override DateTimeOffset GetUtcNow() => base.GetUtcNow() + Offset;
    }

    public async ValueTask DisposeAsync()
    {
        if (Application is not null)
        {
            await Application.DisposeAsync();
        }

        NpgsqlConnection.ClearAllPools();

        if (Directory.Exists(AttachmentDirectory))
        {
            Directory.Delete(AttachmentDirectory, recursive: true);
        }

        await ExecuteOnServerAsync($"DROP DATABASE IF EXISTS \"{database}\" WITH (FORCE)");
    }
}
