// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Security.Claims;
using System.Security.Cryptography;
using System.Text;
using Binguschat.Id.Configuration;
using Binguschat.Id.Database;
using Binguschat.Id.Http.Authentication;
using Binguschat.Id.Models.Responses;
using Microsoft.AspNetCore.Authentication;
using Microsoft.AspNetCore.Authentication.Cookies;
using Microsoft.AspNetCore.DataProtection;
using Microsoft.AspNetCore.Mvc.RazorPages;
using Microsoft.EntityFrameworkCore;

namespace Binguschat.Id.Web;

public sealed class BrowserSession : CookieAuthenticationEvents
{
    public const string Scheme = "BrowserSession";

    public static void PrepareKeyDirectory(AppConfig config)
    {
        var directory = config.Web.KeyDirectory;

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

    public static void Configure(WebApplicationBuilder builder, AppConfig config)
    {
        builder.Services.Configure<RequestLocalizationOptions>(options => options
            .SetDefaultCulture("en")
            .AddSupportedCultures(UiMessages.SupportedLanguages)
            .AddSupportedUICultures(UiMessages.SupportedLanguages));

        var suffix = Convert.ToHexStringLower(SHA256.HashData(Encoding.UTF8.GetBytes(config.Issuer)))[..16];
        var cookiePrefix = builder.Environment.IsDevelopment() ? "binguschat" : "__Host-binguschat";

        builder.Services.AddDataProtection().SetApplicationName($"Binguschat.Id.Web:{config.Issuer}")
            .PersistKeysToFileSystem(new DirectoryInfo(config.Web.KeyDirectory));

        builder.Services.AddScoped<BrowserSession>();

        builder.Services.AddAuthentication(options => options.DefaultScheme = "RequestSession")
            .AddPolicyScheme("RequestSession", null, options =>
            {
                options.ForwardDefaultSelector = context =>
                    context.GetEndpoint()?.Metadata.GetMetadata<PageActionDescriptor>() is not null
                        ? Scheme
                        : IdSessionHandler.SchemeName;
            })
            .AddCookie(Scheme, options =>
            {
                options.Cookie.Name = $"{cookiePrefix}.browser.{suffix}";
                options.Cookie.HttpOnly = true;
                options.Cookie.SameSite = SameSiteMode.Lax;
                options.Cookie.SecurePolicy = builder.Environment.IsDevelopment() ? CookieSecurePolicy.SameAsRequest : CookieSecurePolicy.Always;
                options.LoginPath = "/login";
                options.ExpireTimeSpan = TimeSpan.FromDays(30);
                options.SlidingExpiration = true;
                options.EventsType = typeof(BrowserSession);
            });

        builder.Services.AddAuthorization(options => options.AddPolicy(Scheme,
            policy => policy.AddAuthenticationSchemes(Scheme).RequireAuthenticatedUser()));

        builder.Services.AddRazorPages(options =>
        {
            options.RootDirectory = "/src/Pages";
            options.Conventions.AuthorizeFolder("/Account", Scheme);
        }).AddMvcOptions(options => options.Filters.Add<BrowserPageFilter>());

        builder.Services.AddAntiforgery(options =>
        {
            options.Cookie.Name = $"{cookiePrefix}.antiforgery.{suffix}";
            options.Cookie.SecurePolicy = builder.Environment.IsDevelopment() ? CookieSecurePolicy.SameAsRequest : CookieSecurePolicy.Always;
        });
    }

    public static async Task<bool> SignInAsync(HttpContext context, LoginResponse session)
    {
        var db = context.RequestServices.GetRequiredService<IdDbContext>();
        var userId = await db.IdSessions.Where(item => item.Id == session.SessionId)
            .Select(item => (Guid?)item.UserId).SingleOrDefaultAsync(context.RequestAborted);
        if (userId is null)
        {
            return false;
        }

        var identity = new ClaimsIdentity(
        [
            new Claim(ClaimTypes.NameIdentifier, userId.Value.ToString()),
            new Claim(IdSessionHandler.SessionIdClaim, session.SessionId.ToString())
        ], Scheme);

        await context.SignInAsync(Scheme, new ClaimsPrincipal(identity), new AuthenticationProperties { IsPersistent = true });
        return true;
    }

    public override async Task ValidatePrincipal(CookieValidatePrincipalContext context)
    {
        var principal = context.Principal!;
        if (!Guid.TryParse(principal.FindFirstValue(ClaimTypes.NameIdentifier), out var userId) ||
            !Guid.TryParse(principal.FindFirstValue(IdSessionHandler.SessionIdClaim), out var sessionId))
        {
            context.RejectPrincipal();
            return;
        }

        var db = context.HttpContext.RequestServices.GetRequiredService<IdDbContext>();
        var now = DateTimeOffset.UtcNow;

        int active = await db.IdSessions.Where(session => session.Id == sessionId && session.UserId == userId &&
            session.ExpiresAt > now && db.Users.Any(user => user.Id == userId && user.State == "active"))
            .ExecuteUpdateAsync(setters => setters
                .SetProperty(session => session.LastActivityAt, now)
                .SetProperty(session => session.ExpiresAt, now.AddDays(30)), context.HttpContext.RequestAborted);
        if (active == 0)
        {
            context.RejectPrincipal();
            await context.HttpContext.SignOutAsync(Scheme);
        }
    }
}
