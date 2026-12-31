// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Text.Json;
using System.Text.Json.Serialization;
using Binguschat.Guild.Administration;
using Binguschat.Guild.Configuration;
using Binguschat.Guild.Database;
using Binguschat.Guild.Http;
using Binguschat.Guild.Http.Authentication;
using Binguschat.Guild.Models.Requests;
using Binguschat.Guild.Services.Attachments;
using Binguschat.Guild.Services.Core;
using Binguschat.Guild.Services.Embeds;
using Binguschat.Guild.Services.Events;
using Binguschat.Guild.Services.Domain;
using Binguschat.Guild.Services.Presence;
using Binguschat.Guild.Services.Typing;
using Binguschat.Guild.Services.Voice;
using FluentValidation;
using Microsoft.AspNetCore.Authentication;
using Microsoft.AspNetCore.Mvc;
using Microsoft.EntityFrameworkCore;
using Serilog;
using Serilog.Events;
using Serilog.Filters;

namespace Binguschat.Guild;

public static class Program
{
    public static async Task<int> Main(string[] args)
    {
        Log.Logger = new LoggerConfiguration()
            .MinimumLevel.Information()
            .MinimumLevel.Override("Microsoft.AspNetCore", LogEventLevel.Warning)
            .Filter.ByExcluding(Matching.FromSource("Microsoft.EntityFrameworkCore"))
            .Enrich.FromLogContext()
            .WriteTo.Console(standardErrorFromLevel: LogEventLevel.Verbose,
                outputTemplate: "[{Timestamp:HH:mm:ss} {Level:u3}] {SourceContext} {Message:lj}{NewLine}")
            .CreateLogger();

        try
        {
            return args switch
            {
                ["ctl", .. var commands] => await ControlClient.RunAsync(commands),
                ["origin", .. var commands] => await OriginCommand.RunAsync(commands),
                _ => await RunAsync(args)
            };
        }
        catch (Exception error)
        {
            Log.Fatal("Application terminated ({Type}); check configuration, database and local control availability, {Message}", error.GetType().Name, error.Message);
            return 1;
        }
        finally
        {
            await Log.CloseAndFlushAsync();
        }
    }

    private static async Task<int> RunAsync(string[] args)
    {
        var path = ConfigLoader.ResolvePath(args);
        if (path is null)
        {
            Console.Error.WriteLine("Usage: [--config <path>] | ctl [--config <path>] <command> | origin [--config <path>] set <origin>");
            return 2;
        }

        AppConfig config;
        try
        {
            config = ConfigLoader.Load(path);
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException or InvalidOperationException)
        {
            Log.Error("Configuration failed: {Reason}", error is InvalidOperationException ? error.Message : "Cannot read the configuration file");
            return 2;
        }

        var sourceRoot = Path.GetFullPath("../../..", AppContext.BaseDirectory);
        var contentRoot = File.Exists(Path.Combine(sourceRoot, "Binguschat.Guild.csproj")) ? sourceRoot : AppContext.BaseDirectory;

        await using var app = CreateApplication(new WebApplicationOptions { Args = [], ContentRootPath = contentRoot }, config);
        await InitializeAsync(app);

        await using var control = await LocalAdministration.StartAsync(config, app.Services);

        Log.Information("Guild initialized; membership admission and messaging are not implemented yet");
        await app.RunAsync();
        return 0;
    }

    internal static WebApplication CreateApplication(
        WebApplicationOptions options, AppConfig config, Action<WebApplicationBuilder>? customize = null)
    {
        var builder = WebApplication.CreateBuilder(options);

        builder.Configuration.Sources.Clear();
        builder.Configuration.AddInMemoryCollection();
        builder.Logging.ClearProviders();
        builder.Services.AddSerilog();

        builder.Services.AddSingleton(config);
        builder.Services.AddDbContext<GuildDbContext>(options => DatabaseConfiguration.Configure(options, config.Database));
        builder.Services.AddSingleton<GuildIdentity>();
        builder.Services.AddScoped<GuildSetupService>();

        builder.Services.AddSingleton<IssuerPolicy>();
        builder.Services.AddSingleton(provider => new IssuerDiscovery(
            provider.GetRequiredService<IssuerPolicy>(),
            IssuerDiscovery.CreateHandler(provider.GetRequiredService<IssuerPolicy>()),
            TimeProvider.System,
            provider.GetRequiredService<ILogger<IssuerDiscovery>>()));
        builder.Services.AddSingleton<AdmissionProofVerifier>();
        builder.Services.AddSingleton<SessionDeadlines>();
        builder.Services.AddScoped<ChallengeService>();
        builder.Services.AddScoped<GuildSessionService>();
        builder.Services.AddScoped<GuildAdministration>();
        builder.Services.AddSingleton<EventSignal>();
        builder.Services.AddScoped<EventLog>();
        builder.Services.AddScoped<EventPolls>();
        builder.Services.AddScoped<EventHydrator>();
        builder.Services.AddSingleton<EventHub>();
        builder.Services.AddSingleton<EventDispatcher>();
        builder.Services.AddHostedService(provider => provider.GetRequiredService<EventDispatcher>());
        builder.Services.AddSingleton<EventRetentionWorker>();
        builder.Services.AddHostedService(provider => provider.GetRequiredService<EventRetentionWorker>());
        builder.Services.AddSingleton<RetentionWorker>();
        builder.Services.AddHostedService(provider => provider.GetRequiredService<RetentionWorker>());
        builder.Services.AddSingleton<GuildIconProcessor>();
        builder.Services.AddSingleton<GuildIconStorage>();
        builder.Services.AddSingleton<GuildEmojiProcessor>();
        builder.Services.AddSingleton<GuildEmojiStorage>();
        builder.Services.AddScoped<GuildService>();
        builder.Services.AddScoped<EmojiService>();
        builder.Services.AddScoped<MemberService>();
        builder.Services.AddScoped<RoleService>();
        builder.Services.AddScoped<AuditService>();
        builder.Services.AddScoped<BanService>();
        builder.Services.AddScoped<InviteService>();
        builder.Services.AddScoped<ChannelAccess>();
        builder.Services.AddScoped<ChannelService>();
        builder.Services.AddScoped<MessageService>();
        builder.Services.AddScoped<SearchService>();
        builder.Services.AddScoped<SnapshotService>();
        builder.Services.AddScoped<VoiceService>();
        builder.Services.AddScoped<VoiceAdmission>();
        builder.Services.AddScoped<VoiceWebhookService>();
        builder.Services.AddSingleton<VoiceStates>();
        builder.Services.AddSingleton<VoiceControl>();
        builder.Services.AddSingleton<VoiceEnforcement>();
        builder.Services.AddHostedService(provider => provider.GetRequiredService<VoiceEnforcement>());
        builder.Services.AddSingleton<VoiceBroadcaster>();
        builder.Services.AddHostedService(provider => provider.GetRequiredService<VoiceBroadcaster>());
        builder.Services.AddSingleton<PresenceTracker>();
        builder.Services.AddHostedService(provider => provider.GetRequiredService<PresenceTracker>());
        builder.Services.AddSingleton<TypingBroadcaster>();
        builder.Services.AddHostedService(provider => provider.GetRequiredService<TypingBroadcaster>());
        builder.Services.AddSingleton<LiveKitWebhookVerifier>();
        builder.Services.AddHostedService<VoiceReconciler>();
        builder.Services.AddSingleton(_ => new EmbedFetcher(config, EmbedFetcher.CreateHandler(), TimeProvider.System));
        builder.Services.AddSingleton(provider => new EmbedCache(provider.GetRequiredService<IServiceScopeFactory>(),
            provider.GetRequiredService<EmbedFetcher>(), config, TimeProvider.System));
        builder.Services.AddSingleton<EmbedWorker>();
        builder.Services.AddHostedService(provider => provider.GetRequiredService<EmbedWorker>());
        builder.Services.AddSingleton<AttachmentStorage>();
        builder.Services.AddSingleton<ThumbnailProcessor>();
        builder.Services.AddSingleton<UploadGates>();
        builder.Services.AddScoped<AttachmentService>();
        builder.Services.AddSingleton<AttachmentCleanupWorker>();
        builder.Services.AddHostedService(provider => provider.GetRequiredService<AttachmentCleanupWorker>());

        builder.Services.AddSingleton<LiveKitTokens>();
        builder.Services.AddHttpClient<LiveKitRooms>(LiveKitRooms.Configure)
            .ConfigurePrimaryHttpMessageHandler(() => new SocketsHttpHandler { AllowAutoRedirect = false, PooledConnectionLifetime = TimeSpan.FromMinutes(5) });

        builder.Services.AddAuthentication(GuildSessionHandler.SchemeName)
            .AddScheme<AuthenticationSchemeOptions, GuildSessionHandler>(GuildSessionHandler.SchemeName, _ => { });
        builder.Services.AddAuthorization();
        builder.Services.AddAnonymousLimits(config.Http);

        builder.Services.AddScoped(typeof(ValidationFilter<>));
        builder.Services.AddSingleton<IValidator<ProofRequest>, ProofRequestValidator>();
        builder.Services.AddSingleton<IValidator<CreateSessionRequest>, CreateSessionRequestValidator>();
        builder.Services.AddSingleton<IValidator<UpdateGuildRequest>, UpdateGuildRequestValidator>();
        builder.Services.AddSingleton<IValidator<CreateRoleRequest>, CreateRoleRequestValidator>();
        builder.Services.AddSingleton<IValidator<UpdateRoleRequest>, UpdateRoleRequestValidator>();
        builder.Services.AddSingleton<IValidator<SetMemberRolesRequest>, SetMemberRolesRequestValidator>();
        builder.Services.AddSingleton<IValidator<BanRequest>, BanRequestValidator>();
        builder.Services.AddSingleton<IValidator<CreateInviteRequest>, CreateInviteRequestValidator>();
        builder.Services.AddSingleton<IValidator<CreateChannelRequest>, CreateChannelRequestValidator>();
        builder.Services.AddSingleton<IValidator<UpdateChannelRequest>, UpdateChannelRequestValidator>();
        builder.Services.AddSingleton<IValidator<VoiceSelfRequest>, VoiceSelfRequestValidator>();
        builder.Services.AddSingleton<IValidator<VoiceMemberRequest>, VoiceMemberRequestValidator>();
        builder.Services.AddSingleton<IValidator<SendMessageRequest>, SendMessageRequestValidator>();
        builder.Services.AddSingleton<IValidator<EditMessageRequest>, EditMessageRequestValidator>();
        builder.Services.AddSingleton<IValidator<PresenceRequest>, PresenceRequestValidator>();

        builder.Services.AddControllers()
            .ConfigureApplicationPartManager(parts => parts.FeatureProviders.Add(new ControllerSelection(false)))
            .AddJsonOptions(options => ConfigureJson(options.JsonSerializerOptions))
            .ConfigureApiBehaviorOptions(options =>
            {
                options.SuppressMapClientErrors = true;
                options.InvalidModelStateResponseFactory = _ => new BadRequestObjectResult(
                    ApiResults.ErrorBody(new ApiFailure(400, "invalid_json", "Body must match the request format")));
            });

        builder.Services.ConfigureHttpJsonOptions(options => ConfigureJson(options.SerializerOptions));
        builder.WebHost.ConfigureKestrel(options => options.Limits.MaxRequestBodySize = 64 * 1024);

        var host = config.Http.Host.Contains(':') && !config.Http.Host.StartsWith('[') ? $"[{config.Http.Host}]" : config.Http.Host;
        builder.WebHost.UseUrls($"http://{host}:{config.Http.Port}");

        customize?.Invoke(builder);

        var app = builder.Build();
        app.UseAnonymousLimits(config.Http);
        app.UseApiResponses();
        app.UseProtocolVersion();
        app.UseWebSockets();
        app.UseAuthentication();
        app.UseAuthorization();
        app.MapControllers();

        return app;
    }

    internal static async Task InitializeAsync(WebApplication app)
    {
        await using var scope = app.Services.CreateAsyncScope();
        var db = scope.ServiceProvider.GetRequiredService<GuildDbContext>();

        await db.Database.MigrateAsync();
        await scope.ServiceProvider.GetRequiredService<GuildSetupService>().InitializeAsync(CancellationToken.None);
    }

    internal static void ConfigureJson(JsonSerializerOptions options)
    {
        options.PropertyNamingPolicy = JsonNamingPolicy.SnakeCaseLower;
        options.PropertyNameCaseInsensitive = false;
        options.UnmappedMemberHandling = JsonUnmappedMemberHandling.Disallow;
        options.NumberHandling = JsonNumberHandling.Strict;
        options.AllowDuplicateProperties = false;
        options.MaxDepth = 32;
    }
}
