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
using Binguschat.Id.Configuration;
using Binguschat.Id.Database;
using Binguschat.Id.Models.Responses;
using Binguschat.Id.Services.Core;
using Binguschat.Id.Services.Domain;
using Microsoft.AspNetCore.DataProtection;
using Microsoft.AspNetCore.TestHost;
using Microsoft.Data.Sqlite;
using Microsoft.EntityFrameworkCore;
using Microsoft.EntityFrameworkCore.Query;
using Microsoft.Extensions.DependencyInjection.Extensions;
using NSec.Cryptography;
using Xunit;

namespace Binguschat.Id.Tests;

public sealed record TestAccount(Guid Id, string Username, string Email, string Password, string RecoveryCode, string Token, Guid SessionId);

public sealed class TestApplication : IAsyncDisposable
{
    public static readonly JsonSerializerOptions JsonOptions = new() { PropertyNamingPolicy = JsonNamingPolicy.SnakeCaseLower };

    private readonly SqliteConnection keeper;
    private readonly string environment;
    private readonly byte[] signingSeed = System.Security.Cryptography.RandomNumberGenerator.GetBytes(32);
    private readonly IDataProtectionProvider browserKeys = new EphemeralDataProtectionProvider();

    public WebApplication Application { get; private set; } = null!;
    public MemoryEmailService Mail { get; } = new();
    public MemoryBlobStorage Blobs { get; } = new();

    public AppConfig Config { get; } = new()
    {
        Issuer = "https://id.test",
        Http = new HttpOptions { AnonymousRequestsPerMinute = 1_000_000 },
        Administration = new() { Enabled = false },
        Retention = new() { Enabled = false },
        BlobScan = new() { Enabled = false },

        // Mail goes to MemoryEmailService; the host only turns email on.
        Smtp = new() { Host = "127.0.0.1", Security = "none", From = "no-reply@id.test" }
    };

    private TestApplication(string environment)
    {
        this.environment = environment;
        keeper = new SqliteConnection($"Data Source=binguschat-tests-{Guid.NewGuid():N};Mode=Memory;Cache=Shared;Foreign Keys=True");
    }

    public static async Task<TestApplication> StartAsync(string environment = "Development")
    {
        var fixture = new TestApplication(environment);

        try
        {
            await fixture.keeper.OpenAsync();
            await fixture.StartHostAsync();
            return fixture;
        }
        catch
        {
            await fixture.DisposeAsync();
            throw;
        }
    }

    public async Task RestartAsync()
    {
        await Application.DisposeAsync();
        Application = null!;
        await StartHostAsync();
    }

    private async Task StartHostAsync()
    {
        var fixture = this;
        var contentRoot = Assembly.GetExecutingAssembly().GetCustomAttributes<AssemblyMetadataAttribute>()
            .Single(item => item.Key == "TestContentRoot").Value!;

        fixture.Application = Program.CreateApplication(new WebApplicationOptions
        {
            Args = [],
            ContentRootPath = contentRoot,
            EnvironmentName = fixture.environment,
            ApplicationName = typeof(Program).Assembly.GetName().Name
        }, fixture.Config, builder =>
        {
            builder.WebHost.UseTestServer();
            builder.Logging.ClearProviders();
            builder.Logging.AddConsole().SetMinimumLevel(LogLevel.Error);

            builder.Services.RemoveAll<IdDbContext>();
            builder.Services.RemoveAll<DbContextOptions>();
            builder.Services.RemoveAll<DbContextOptions<IdDbContext>>();

            builder.Services.AddDbContext<SqliteIdDbContext>(options => options
                .UseSqlite(fixture.keeper.ConnectionString)
                .UseSnakeCaseNamingConvention()
                .UseQueryTrackingBehavior(QueryTrackingBehavior.NoTracking)
                .ReplaceService<IEvaluatableExpressionFilter, SqliteClockEvaluation>()
                .AddInterceptors(new SqliteTransactions())
                .EnableDetailedErrors());
            builder.Services.AddScoped<IdDbContext>(provider => provider.GetRequiredService<SqliteIdDbContext>());

            builder.Services.AddScoped<Binguschat.Id.Administration.AdminService>();

            builder.Services.RemoveAll<IEmailService>();
            builder.Services.AddSingleton<IEmailService>(fixture.Mail);
            builder.Services.RemoveAll<IBlobStorage>();
            builder.Services.AddSingleton<IBlobStorage>(fixture.Blobs);
            builder.Services.RemoveAll<SigningKeys>();
            builder.Services.AddSingleton(_ => new SigningKeys(Key.Import(SignatureAlgorithm.Ed25519, fixture.signingSeed, KeyBlobFormat.RawPrivateKey), []));
            builder.Services.AddSingleton<IDataProtectionProvider>(fixture.browserKeys);

            // Queue consumers remain real; scheduled maintenance is driven explicitly by tests.
            foreach (var descriptor in builder.Services.Where(item => item.ServiceType == typeof(IHostedService) &&
                item.ImplementationType is not null && new[]
                {
                    typeof(RetentionWorker), typeof(BlobCleanupWorker), typeof(BlobOrphanScanner), typeof(DataExportWorker)
                }.Contains(item.ImplementationType)).ToArray())
            {
                builder.Services.Remove(descriptor);
            }
        });

        await fixture.WithDbAsync(db => db.Database.EnsureCreatedAsync());
        await fixture.Application.StartAsync();
    }

    public HttpClient Client(string? token = null)
    {
        var client = Application.GetTestClient();
        client.BaseAddress = new Uri("https://id.test");
        if (token is not null)
            client.DefaultRequestHeaders.Authorization = new AuthenticationHeaderValue("Bearer", token);
        return client;
    }

    public async Task WithDbAsync(Func<IdDbContext, Task> action)
    {
        await using var scope = Application.Services.CreateAsyncScope();
        await action(scope.ServiceProvider.GetRequiredService<IdDbContext>());
    }

    public Task ExpireEmailCooldownAsync(IdDbContext db, Guid userId, string purpose) =>
        db.EmailSendLimits.Where(item => item.UserId == userId && item.Purpose == purpose)
            .ExecuteUpdateAsync(setters => setters.SetProperty(item => item.NextSendAt, DateTimeOffset.UtcNow.AddSeconds(-1)));

    public async Task WithServiceAsync<TService>(Func<TService, Task> action) where TService : notnull
    {
        await using var scope = Application.Services.CreateAsyncScope();
        await action(scope.ServiceProvider.GetRequiredService<TService>());
    }

    public async Task<T> WithServiceAsync<TService, T>(Func<TService, Task<T>> action) where TService : notnull
    {
        await using var scope = Application.Services.CreateAsyncScope();
        return await action(scope.ServiceProvider.GetRequiredService<TService>());
    }

    public async Task<TestAccount> AccountAsync(bool verify = true)
    {
        string username = "u_" + Guid.NewGuid().ToString("N")[..16];
        string email = username + "@example.test";
        const string password = "test-password";
        using var client = Client();

        using var response = await client.PostAsJsonAsync("/api/v1/auth/register", new { username, email, password });
        await ExpectAsync(response, HttpStatusCode.Created);
        var registered = (await response.Content.ReadFromJsonAsync<RegistrationResponse>(JsonOptions))!;

        if (verify)
        {
            var message = await Mail.WaitAsync("verification", email);
            using var confirm = await client.PostAsJsonAsync("/api/v1/auth/verify-email/confirm", new { email, code = message.Secret });
            await ExpectAsync(confirm, HttpStatusCode.NoContent);
        }

        using var login = await client.PostAsJsonAsync("/api/v1/auth/login", new { login = username, password });
        await ExpectAsync(login, HttpStatusCode.OK);
        var session = (await login.Content.ReadFromJsonAsync<LoginResponse>(JsonOptions))!;

        return new TestAccount(registered.Account.Id, username, email, password, registered.RecoveryCode, session.Token, session.SessionId);
    }

    public static async Task ExpectAsync(HttpResponseMessage response, HttpStatusCode status) =>
        Assert.True(response.StatusCode == status, $"Expected {(int)status}, got {(int)response.StatusCode}: {await response.Content.ReadAsStringAsync()}");

    public async ValueTask DisposeAsync()
    {
        if (Application is not null)
            await Application.DisposeAsync();
        await keeper.DisposeAsync();
        System.Security.Cryptography.CryptographicOperations.ZeroMemory(signingSeed);
    }
}
