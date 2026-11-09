// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Net;
using Xunit;

namespace Binguschat.Id.Tests;

public sealed class BrowserTests
{
    private static TestApplication App => TestProgram.App;

    [Theory]
    [InlineData("Development")]
    [InlineData("Production")]
    public async Task Public_form_pages_render_and_emit_antiforgery_tokens(string environment)
    {
        await using var app = await TestApplication.StartAsync(environment);
        using var browser = new TestBrowser(app);
        foreach (var path in new[] { "/register", "/login", "/verify-email", "/reset-password", "/recover", "/confirm-email-change" })
        {
            using var page = await browser.GetAsync(path);
            await TestApplication.ExpectAsync(page, HttpStatusCode.OK);
            var html = await page.Content.ReadAsStringAsync();
            Assert.Contains("__RequestVerificationToken", html);
            Assert.DoesNotContain("<style", html);
            Assert.DoesNotContain("style=", html);
            Assert.DoesNotContain("stylesheet", html);
            Assert.Contains("no-store", page.Headers.CacheControl!.ToString());
        }
        Assert.Contains(browser.CookieHeaders, header => header.Contains("httponly", StringComparison.OrdinalIgnoreCase));
        if (environment == "Production")
        {
            Assert.Contains(browser.CookieHeaders, header => header.StartsWith("__Host-", StringComparison.Ordinal) && header.Contains("secure", StringComparison.OrdinalIgnoreCase));
        }
    }

    [Fact]
    public async Task Browser_registration_login_profile_and_logout_use_real_form_handlers()
    {
        using var browser = new TestBrowser(App);
        string username = "browser_" + Guid.NewGuid().ToString("N")[..12];
        using var registered = await browser.PostFormAsync("/register", new()
        {
            ["Input.Username"] = username,
            ["Input.Email"] = username + "@example.test",
            ["Input.Password"] = "browser8"
        });
        await TestApplication.ExpectAsync(registered, HttpStatusCode.OK);
        string html = await registered.Content.ReadAsStringAsync();
        Assert.Contains("was created", html);
        Assert.Contains("Save your recovery code", html);
        Assert.DoesNotContain("browser8", html);
        using var login = await browser.PostFormAsync("/login", new() { ["Input.Login"] = username, ["Input.Password"] = "browser8" });
        await TestApplication.ExpectAsync(login, HttpStatusCode.OK);
        Assert.Contains("<h1>Your account</h1>", await login.Content.ReadAsStringAsync());
        using var edited = await browser.PostFormAsync("/account/profile", new() { ["Input.DisplayName"] = "Browser Profile", ["Input.Bio"] = "Temporary bio" });
        await TestApplication.ExpectAsync(edited, HttpStatusCode.OK);
        Assert.Contains("Browser Profile", await edited.Content.ReadAsStringAsync());
        using var cleared = await browser.PostFormAsync("/account/profile", new() { ["Input.DisplayName"] = "Browser Profile", ["Input.Bio"] = "" });
        Assert.DoesNotContain("Temporary bio", await cleared.Content.ReadAsStringAsync());
        using var logout = await browser.PostFormAsync("/account/logout", new(), "/account");
        await TestApplication.ExpectAsync(logout, HttpStatusCode.OK);
        using var protectedPage = await browser.GetAsync("/account", followRedirects: false);
        await TestApplication.ExpectAsync(protectedPage, HttpStatusCode.Redirect);
        Assert.Equal("/login", new Uri(new Uri("https://id.test"), protectedPage.Headers.Location!).AbsolutePath);
    }

    [Fact]
    public async Task Browser_cookies_cannot_authenticate_native_API_or_expose_admin_routes()
    {
        var account = await App.AccountAsync();
        using var browser = new TestBrowser(App);
        await browser.LoginAsync(account);
        using var api = await browser.GetAsync("/api/v1/me");
        await TestApplication.ExpectAsync(api, HttpStatusCode.Unauthorized);
        using var admin = await browser.GetAsync("/control/status");
        await TestApplication.ExpectAsync(admin, HttpStatusCode.NotFound);
        using var profile = await browser.GetAsync("/account/profile");
        string html = await profile.Content.ReadAsStringAsync();
        Assert.Contains("vendor/cropperjs/cropper.min.js", html);
        Assert.Contains("<details", html);
        Assert.DoesNotContain("<dialog", html);
    }

    [Fact]
    public async Task Missing_antiforgery_and_unconfirmed_deletion_do_not_mutate_the_account()
    {
        var account = await App.AccountAsync();
        using var browser = new TestBrowser(App);
        await browser.LoginAsync(account);
        using var forged = await browser.SendAsync(new HttpRequestMessage(HttpMethod.Post, "/account/profile")
        {
            Content = new FormUrlEncodedContent(new Dictionary<string, string> { ["Input.DisplayName"] = "forged" })
        });
        await TestApplication.ExpectAsync(forged, HttpStatusCode.BadRequest);
        using var unconfirmed = await browser.PostFormAsync("/account/security?handler=Delete", new() { ["Delete.Password"] = account.Password });
        await TestApplication.ExpectAsync(unconfirmed, HttpStatusCode.OK);
        var html = await unconfirmed.Content.ReadAsStringAsync();
        Assert.Contains("Confirm that you want to delete", html);
        Assert.DoesNotContain(account.Password, html);
        using var stillActive = await browser.GetAsync("/account");
        Assert.Contains(account.Username, await stillActive.Content.ReadAsStringAsync());
        using var deleted = await browser.PostFormAsync("/account/security?handler=Delete", new()
        {
            ["Delete.Password"] = account.Password,
            ["confirmDelete"] = "true"
        });
        await TestApplication.ExpectAsync(deleted, HttpStatusCode.OK);
        Assert.Contains("Your account has been deleted", await deleted.Content.ReadAsStringAsync());
    }

    [Fact]
    public async Task Browser_session_survives_application_restart_when_external_state_is_preserved()
    {
        var account = await App.AccountAsync();
        using var browser = new TestBrowser(App);
        await browser.LoginAsync(account);
        await App.RestartAsync();
        browser.Reconnect();
        using var page = await browser.GetAsync("/account", followRedirects: false);
        await TestApplication.ExpectAsync(page, HttpStatusCode.OK);
        Assert.Contains(account.Username, await page.Content.ReadAsStringAsync());
    }

}
