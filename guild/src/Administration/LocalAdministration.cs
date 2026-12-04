// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Net;
using System.Net.Sockets;
using Binguschat.Guild.Configuration;
using Binguschat.Guild.Database;
using Binguschat.Guild.Http;
using Binguschat.Guild.Models.Requests;
using FluentValidation;
using Microsoft.AspNetCore.Mvc;
using Binguschat.Guild.Services.Core;
using Binguschat.Guild.Services.Domain;
using Binguschat.Guild.Services.Events;
using Binguschat.Guild.Services.Presence;
using Binguschat.Guild.Services.Voice;
using Serilog;

namespace Binguschat.Guild.Administration;

public sealed class LocalAdministration : IAsyncDisposable
{
    private readonly string directory;
    private readonly FileStream ownership;
    private WebApplication? app;

    private LocalAdministration(string directory, FileStream ownership)
    {
        this.directory = directory;
        this.ownership = ownership;
    }

    /// <summary>
    /// Starts the private control host. <paramref name="services"/> are the public application's: the event
    /// hub, signal and dispatcher are shared, so operator actions close sockets and wake delivery at once.
    /// </summary>
    public static async Task<LocalAdministration?> StartAsync(AppConfig config, IServiceProvider services)
    {
        if (!config.Administration.Enabled)
        {
            return null;
        }

        var directory = config.Administration.Directory;
        PrepareDirectory(directory);

        // Never unlink the lock file: that could let two processes lock different inodes.
        var ownership = new FileStream(Path.Combine(directory, "server.lock"), FileMode.OpenOrCreate, FileAccess.ReadWrite, FileShare.None);
        var control = new LocalAdministration(directory, ownership);

        try
        {
            var token = Secrets.Generate();
            bool unix = Socket.OSSupportsUnixDomainSockets;
            if (unix)
            {
                File.Delete(Path.Combine(directory, "control.sock"));

                try
                {
                    control.app = await StartHostAsync(config, services, token, true);
                }
                catch (Exception error) when (error is IOException or SocketException or UnauthorizedAccessException or PlatformNotSupportedException or ArgumentException)
                {
                    Log.Warning("Control socket unavailable ({Type}); using loopback TCP", error.GetType().Name);
                    unix = false;
                }
            }

            if (!unix)
            {
                control.app = await StartHostAsync(config, services, token, false);
            }

            if (unix && !OperatingSystem.IsWindows())
            {
                File.SetUnixFileMode(Path.Combine(directory, "control.sock"), UnixFileMode.UserRead | UnixFileMode.UserWrite);
            }

            WritePrivate(Path.Combine(directory, "token"), token);
            WritePrivate(Path.Combine(directory, "endpoint"), unix ? "unix" : $"tcp:{config.Administration.FallbackPort}");

            Log.Information("Local administration ready using {Transport}", unix ? "Unix socket" : "loopback TCP");
            return control;
        }
        catch
        {
            await control.DisposeAsync();
            throw;
        }
    }

    private static async Task<WebApplication> StartHostAsync(AppConfig config, IServiceProvider services, string token, bool unix)
    {
        var builder = WebApplication.CreateBuilder(new WebApplicationOptions { Args = [] });

        // Admin endpoints are code-defined only; environment/appsettings must not add listeners.
        builder.Configuration.Sources.Clear();
        builder.Configuration.AddInMemoryCollection();
        builder.Logging.ClearProviders();
        builder.Services.AddSerilog();
        builder.Services.AddSingleton(config);
        builder.Services.AddDbContext<GuildDbContext>(options => DatabaseConfiguration.Configure(options, config.Database));
        builder.Services.AddScoped<OwnerService>();

        builder.Services.AddScoped<EventLog>();
        builder.Services.AddScoped<ControlService>();
        builder.Services.AddScoped<GuildAdministration>();
        builder.Services.AddScoped<InviteService>();
        builder.Services.AddScoped<ChannelAccess>();
        builder.Services.AddScoped<ChannelService>();
        builder.Services.AddSingleton(services.GetRequiredService<EventSignal>());
        builder.Services.AddSingleton(services.GetRequiredService<EventHub>());
        builder.Services.AddSingleton(services.GetRequiredService<EventDispatcher>());
        builder.Services.AddSingleton(services.GetRequiredService<VoiceEnforcement>());
        builder.Services.AddSingleton(services.GetRequiredService<PresenceTracker>());
        builder.Services.AddSingleton(services.GetRequiredService<IssuerPolicy>());
        builder.Services.AddSingleton(services.GetRequiredService<GuildIdentity>());
        builder.Services.AddScoped(typeof(ValidationFilter<>));
        builder.Services.AddSingleton<IValidator<SetOwnerRequest>, SetOwnerRequestValidator>();
        builder.Services.AddSingleton<IValidator<RevokeSessionsRequest>, RevokeSessionsRequestValidator>();
        builder.Services.AddSingleton<IValidator<SetMembershipRequest>, SetMembershipRequestValidator>();
        builder.Services.AddSingleton<IValidator<CreateInviteRequest>, CreateInviteRequestValidator>();
        builder.Services.AddSingleton<IValidator<CreateChannelRequest>, CreateChannelRequestValidator>();

        builder.Services.AddControllers()
            .ConfigureApplicationPartManager(parts => parts.FeatureProviders.Add(new ControllerSelection(true)))
            .AddJsonOptions(options => Program.ConfigureJson(options.JsonSerializerOptions))
            .ConfigureApiBehaviorOptions(options =>
            {
                options.SuppressMapClientErrors = true;
                options.InvalidModelStateResponseFactory = _ => new BadRequestObjectResult(
                    ApiResults.ErrorBody(new ApiFailure(400, "invalid_json", "Body must match the request format")));
            });

        builder.WebHost.ConfigureKestrel(options =>
        {
            options.Limits.MaxRequestBodySize = 4096;

            if (unix)
            {
                options.ListenUnixSocket(Path.Combine(config.Administration.Directory, "control.sock"));
            }
            else
            {
                options.Listen(IPAddress.Loopback, config.Administration.FallbackPort);
            }
        });

        var app = builder.Build();
        var tokenHash = Secrets.Hash(token);
        var origin = unix ? "http://localhost" : $"http://localhost:{config.Administration.FallbackPort}";
        app.UseApiResponses();

        app.Use(async (context, next) =>
        {
            var host = context.Request.Host;
            bool local = unix || context.Connection.RemoteIpAddress is { } address && IPAddress.IsLoopback(address);
            bool validHost = host.Host.Equals("localhost", StringComparison.OrdinalIgnoreCase) &&
                host.Port == (unix ? null : config.Administration.FallbackPort);

            var suppliedOrigin = context.Request.Headers.Origin;
            var credential = context.Request.Headers["X-Guild-Control"];

            if (!local || !validHost ||
                (suppliedOrigin.Count != 0 && (suppliedOrigin.Count != 1 || suppliedOrigin[0] != origin)) ||
                credential.Count != 1 || credential[0] is not { Length: 43 } secret || !Secrets.Matches(secret, tokenHash))
            {
                await ApiResults.WriteFailureAsync(context, new ApiFailure(403, "control_access_denied", "Local control access denied"));
                return;
            }

            await next(context);
        });
        app.MapControllers();

        try
        {
            await app.StartAsync();
            return app;
        }
        catch
        {
            await app.DisposeAsync();
            throw;
        }
    }

    private static void PrepareDirectory(string directory)
    {
        // Existing symlinks in any directory component are not accepted for local credentials.
        for (var current = new DirectoryInfo(directory); current is not null; current = current.Parent)
        {
            if (current.LinkTarget is not null)
            {
                throw new IOException("Control directory must not contain symbolic links");
            }
        }

        if (OperatingSystem.IsWindows())
        {
            Directory.CreateDirectory(directory);
        }
        else
        {
            Directory.CreateDirectory(directory, UnixFileMode.UserRead | UnixFileMode.UserWrite | UnixFileMode.UserExecute);
            File.SetUnixFileMode(directory, UnixFileMode.UserRead | UnixFileMode.UserWrite | UnixFileMode.UserExecute);
        }
    }

    private static void WritePrivate(string path, string value)
    {
        var temporary = path + "." + Guid.NewGuid().ToString("N");

        try
        {
            var options = new FileStreamOptions { Mode = FileMode.CreateNew, Access = FileAccess.Write };
            if (!OperatingSystem.IsWindows())
            {
                options.UnixCreateMode = UnixFileMode.UserRead | UnixFileMode.UserWrite;
            }

            using (var writer = new StreamWriter(new FileStream(temporary, options)))
            {
                writer.Write(value);
            }

            File.Move(temporary, path, overwrite: true);
        }
        finally
        {
            File.Delete(temporary);
        }
    }

    public async ValueTask DisposeAsync()
    {
        try
        {
            if (app is not null)
            {
                using var timeout = new CancellationTokenSource(TimeSpan.FromSeconds(5));
                await app.StopAsync(timeout.Token);
                await app.DisposeAsync();
            }
        }
        finally
        {
            try
            {
                File.Delete(Path.Combine(directory, "endpoint"));
                File.Delete(Path.Combine(directory, "token"));
                File.Delete(Path.Combine(directory, "control.sock"));
            }
            finally
            {
                ownership.Dispose();
            }
        }
    }
}
