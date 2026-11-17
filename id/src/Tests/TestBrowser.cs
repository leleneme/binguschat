// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Net;
using System.Text.RegularExpressions;
using Xunit;

namespace Binguschat.Id.Tests;

public sealed class TestBrowser(TestApplication app) : IDisposable
{
    private HttpClient client = app.Client();
    private readonly Dictionary<string, string> cookies = new();

    public List<string> CookieHeaders { get; } = [];

    public async Task<HttpResponseMessage> SendAsync(HttpRequestMessage request, bool followRedirects = true)
    {
        for (int redirects = 0; redirects < 10; redirects++)
        {
            if (cookies.Count > 0)
            {
                request.Headers.Add("Cookie", string.Join("; ", cookies.Select(item => item.Key + "=" + item.Value)));
            }

            var response = await client.SendAsync(request);
            if (response.Headers.TryGetValues("Set-Cookie", out var values))
            {
                foreach (var value in values)
                {
                    CookieHeaders.Add(value);
                    var pair = value.Split(';')[0].Split('=', 2);
                    if (pair[1].Length == 0)
                        cookies.Remove(pair[0]);
                    else
                        cookies[pair[0]] = pair[1];
                }
            }

            if (!followRedirects || response.Headers.Location is not { } location || (int)response.StatusCode is < 300 or >= 400)
            {
                return response;
            }

            Assert.True(!location.IsAbsoluteUri || location.GetLeftPart(UriPartial.Authority) == "https://id.test");
            request.Dispose();
            response.Dispose();
            request = new HttpRequestMessage(HttpMethod.Get, location);
        }

        throw new InvalidOperationException("Redirect loop");
    }

    public Task<HttpResponseMessage> GetAsync(string path, bool followRedirects = true) =>
        SendAsync(new HttpRequestMessage(HttpMethod.Get, path), followRedirects);

    public async Task<HttpResponseMessage> PostFormAsync(string path, Dictionary<string, string> values, string? tokenPage = null)
    {
        using var page = await GetAsync(tokenPage ?? path.Split('?')[0]);
        await TestApplication.ExpectAsync(page, HttpStatusCode.OK);

        string html = await page.Content.ReadAsStringAsync();
        var match = Regex.Match(html, "name=\"__RequestVerificationToken\"[^>]*value=\"([^\"]+)\"");
        Assert.True(match.Success, "Page did not render an antiforgery token");

        values["__RequestVerificationToken"] = WebUtility.HtmlDecode(match.Groups[1].Value);
        return await SendAsync(new HttpRequestMessage(HttpMethod.Post, path) { Content = new FormUrlEncodedContent(values) });
    }

    public async Task LoginAsync(TestAccount account)
    {
        using var response = await PostFormAsync("/login", new()
        {
            ["Input.Login"] = account.Username,
            ["Input.Password"] = account.Password
        });
        await TestApplication.ExpectAsync(response, HttpStatusCode.OK);

        Assert.Contains("<h1>Your account</h1>", await response.Content.ReadAsStringAsync());
    }

    public void Reconnect()
    {
        client.Dispose();
        client = app.Client();
    }

    public void Dispose() => client.Dispose();
}
