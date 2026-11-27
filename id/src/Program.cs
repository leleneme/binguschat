// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Text.Json;
using System.Text.Json.Serialization;
using Binguschat.Id.Administration;
using Binguschat.Id.Configuration;
using Binguschat.Id.Database;
using Binguschat.Id.Http;
using Binguschat.Id.Http.Authentication;
using Binguschat.Id.Models.Requests;
using Binguschat.Id.Services.Core;
using Binguschat.Id.Services.Domain;
using Binguschat.Id.Web;
using FluentValidation;
using Microsoft.AspNetCore.Mvc;
using Microsoft.EntityFrameworkCore;
using Serilog;
using Serilog.Events;
using Serilog.Filters;

namespace Binguschat.Id;

public static class Program
{
    public static async Task<int> Main(string[] args)
    {
        Log.Logger = new LoggerConfiguration()
            .MinimumLevel.Information()
            .MinimumLevel.Override("Microsoft.AspNetCore", LogEventLevel.Warning)
            .Filter.ByExcluding(Matching.FromSource("Microsoft.EntityFrameworkCore"))
            .Enrich.FromLogContext()
            .WriteTo.Console(
                standardErrorFromLevel: LogEventLevel.Verbose,
                outputTemplate: "[{Timestamp:HH:mm:ss} {Level:u3}] {SourceContext} {Message:lj}{NewLine}{Exception}")
            .CreateLogger();

        try
        {
            return args is ["ctl", .. var commands] ? await ControlClient.RunAsync(commands) : await RunAsync(args);
        }
        catch (Exception error)
        {
            Log.Fatal("Application terminated unexpectedly ({Type})", error.GetType().Name);
            return 1;
        }
        finally
        {
            await Log.CloseAndFlushAsync();
        }
    }

    private static async Task<int> RunAsync(string[] args)
    {
        var configFile = args switch
        {
            [] => File.Exists("config/local.toml") ? "config/local.toml" : "id/config/local.toml",
            ["--config", var path] => path,
            _ => null
        };

        if (configFile is null)
        {
            Log.Error("Usage: [--config <path>] | ctl [--config <path>] <command>");
            return 2;
        }

        AppConfig config;

        try
        {
            config = ConfigLoader.Load(configFile);
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException or InvalidOperationException)
        {
            var message = error is InvalidOperationException
                ? error.Message
                : $"Cannot read configuration file: {Path.GetFullPath(configFile)}";

            Log.Error("Configuration failed: {Reason}", message);
            return 2;
        }

        var sourceRoot = Path.GetFullPath("../../..", AppContext.BaseDirectory);
        var contentRoot = File.Exists(Path.Combine(sourceRoot, "Binguschat.Id.csproj")) ? sourceRoot : AppContext.BaseDirectory;

        if (config.Web.Enabled)
        {
            BrowserSession.PrepareKeyDirectory(config);
        }

        await using var app = CreateApplication(new WebApplicationOptions { Args = [], ContentRootPath = contentRoot }, config);

        try
        {
            // Resolve eagerly: discovery must never start with a missing or invalid signing key.
            app.Services.GetRequiredService<SigningKeys>();
        }
        catch (Exception error)
        {
            Log.Error("Signing-key initialization failed ({Type}). Check Ed25519 PEM files and permissions", error.GetType().Name);
            return 2;
        }

        try
        {
            await InitializeDatabaseAsync(app.Services);
        }
        catch (Exception error)
        {
            Log.Error(
                "PostgreSQL initialization failed ({Type}). Check connectivity and database migration compatibility",
                error.GetType().Name);

            return 1;
        }

        LocalAdministration? administration;

        try
        {
            administration = await LocalAdministration.StartAsync(config);
        }
        catch (Exception error)
        {
            Log.Error("Local administration initialization failed ({Type}). Check control directory permissions, another running server, and fallback port", error.GetType().Name);
            return 1;
        }

        await using var control = administration;
        await app.RunAsync();
        return 0;
    }

    internal static WebApplication CreateApplication(
        WebApplicationOptions options, AppConfig config, Action<WebApplicationBuilder>? customize = null)
    {
        var builder = WebApplication.CreateBuilder(options);
        builder.Logging.ClearProviders();
        builder.Services.AddSerilog();

        ConfigureServices(builder, config);
        ConfigureHttp(builder, config.Http);

        if (config.Web.Enabled)
        {
            BrowserSession.Configure(builder, config);
        }

        customize?.Invoke(builder);
        var app = builder.Build();

        if (!app.Environment.IsDevelopment())
        {
            // Kestrel only listens on plain HTTP and the issuer must be HTTPS, so production traffic always
            // arrives through a TLS-terminating proxy. Take the scheme from the configured issuer rather than
            // trusting X-Forwarded-Proto, so secure cookies and antiforgery work without a proxy allowlist.
            app.Use((context, next) =>
            {
                context.Request.Scheme = Uri.UriSchemeHttps;
                return next(context);
            });
        }

        app.UseApiResponses();
        app.UseAnonymousLimits(config.Http);

        if (config.Web.Enabled)
        {
            app.UseRequestLocalization();
            app.UseStaticFiles();
        }

        app.UseAuthentication();
        app.UseAuthorization();
        app.MapControllers();

        if (config.Web.Enabled)
        {
            app.MapRazorPages();
        }

        if (app.Environment.IsDevelopment())
        {
            app.MapOpenApi();
        }

        return app;
    }

    private static void ConfigureServices(WebApplicationBuilder builder, AppConfig config)
    {
        var services = builder.Services;

        services.AddSingleton(config);
        services.AddDbContext<IdDbContext>(options => DatabaseConfiguration.Configure(options, config.Database));

        services.AddSingleton<SigningKeys>();
        services.AddSingleton<PasswordHasher>();
        services.AddSingleton<IEmailService, EmailService>();
        services.AddSingleton<IBlobStorage, FileSystemBlobStorage>();
        services.AddSingleton<AvatarImageProcessor>();

        services.AddAuthentication(IdSessionHandler.SchemeName)
            .AddScheme<Microsoft.AspNetCore.Authentication.AuthenticationSchemeOptions, IdSessionHandler>(
                IdSessionHandler.SchemeName, _ => { });
        services.AddAuthorization();

        services.AddScoped<RegistrationService>();
        services.AddScoped<LoginService>();
        services.AddScoped<SessionService>();
        services.AddScoped<GuildAdmissionService>();
        services.AddScoped<ProfileService>();
        services.AddScoped<PublicProfileService>();
        services.AddScoped<PasswordService>();
        services.AddScoped<AccountService>();
        services.AddScoped<RetentionService>();
        services.AddHostedService<RetentionWorker>();
        services.AddScoped<DataExportService>();
        services.AddHostedService<DataExportWorker>();
        services.AddScoped<UsernameReservations>();
        services.AddScoped<BlobMaintenance>();
        services.AddHostedService<BlobCleanupWorker>();
        services.AddHostedService<BlobOrphanScanner>();
        services.AddSingleton<PasswordResetRequests>();
        services.AddHostedService(provider => provider.GetRequiredService<PasswordResetRequests>());
        services.AddScoped<EmailVerificationService>();
        services.AddScoped<AvatarService>();

        services.AddSingleton<IValidator<RegistrationRequest>, RegistrationValidator>();
        services.AddSingleton<IValidator<LoginRequest>, LoginValidator>();
        services.AddSingleton<IValidator<CreateDataExportRequest>, CreateDataExportRequestValidator>();
        services.AddSingleton<IValidator<GuildAdmissionRequest>, GuildAdmissionValidator>();
        services.AddSingleton<IValidator<LogoutAllRequest>, LogoutAllValidator>();
        services.AddSingleton<IValidator<UpdateProfileRequest>, UpdateProfileValidator>();
        services.AddSingleton<IValidator<ChangeUsernameRequest>, ChangeUsernameValidator>();
        services.AddSingleton<IValidator<ChangeEmailRequest>, ChangeEmailRequestValidator>();
        services.AddSingleton<IValidator<ConfirmEmailChangeRequest>, ConfirmEmailChangeRequestValidator>();
        services.AddSingleton<IValidator<DeleteAccountRequest>, DeleteAccountRequestValidator>();
        services.AddSingleton<IValidator<ChangePasswordRequest>, ChangePasswordRequestValidator>();
        services.AddSingleton<IValidator<RegenerateRecoveryCodeRequest>, RegenerateRecoveryCodeRequestValidator>();
        services.AddSingleton<IValidator<PasswordResetRequest>, PasswordResetRequestValidator>();
        services.AddSingleton<IValidator<ConfirmPasswordResetRequest>, ConfirmPasswordResetRequestValidator>();
        services.AddSingleton<IValidator<RecoverAccountRequest>, RecoverAccountRequestValidator>();
        services.AddSingleton<IValidator<EmailVerificationRequest>, EmailVerificationValidator>();
        services.AddSingleton<IValidator<ResendVerificationRequest>, ResendVerificationValidator>();

        services.AddSingleton<VerificationResends>();
        services.AddHostedService(provider => provider.GetRequiredService<VerificationResends>());
        services.Configure<HostOptions>(options => options.ShutdownTimeout = TimeSpan.FromSeconds(5));
    }

    private static void ConfigureHttp(WebApplicationBuilder builder, HttpOptions config)
    {
        builder.Services.AddScoped(typeof(ValidationFilter<>));
        builder.Services.AddAnonymousLimits(config);
        builder.Services.AddOpenApi(options => options.AddOperationTransformer(ApiDocumentation.DescribeAsync));

        builder.Services.AddControllers()
            .ConfigureApplicationPartManager(parts => parts.FeatureProviders.Add(new ControllerSelection(false)))
            .AddJsonOptions(options => ConfigureJson(options.JsonSerializerOptions))
            .ConfigureApiBehaviorOptions(options =>
            {
                options.SuppressMapClientErrors = true;
                options.InvalidModelStateResponseFactory = _ => new BadRequestObjectResult(
                    ApiResults.ErrorBody(new ApiFailure(
                        400,
                        "invalid_json",
                        "Body must be valid JSON matching the request format")));
            });

        builder.Services.ConfigureHttpJsonOptions(options => ConfigureJson(options.SerializerOptions));

        builder.WebHost.ConfigureKestrel(options =>
        {
            options.Limits.MaxRequestBodySize = 64 * 1024;
        });

        var host = config.Host.Contains(':') && !config.Host.StartsWith('[')
            ? $"[{config.Host}]"
            : config.Host;

        builder.WebHost.UseUrls($"http://{host}:{config.Port}");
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

    private static async Task InitializeDatabaseAsync(IServiceProvider services)
    {
        await using var scope = services.CreateAsyncScope();
        var db = scope.ServiceProvider.GetRequiredService<IdDbContext>();

        await db.Database.MigrateAsync();
    }
}
