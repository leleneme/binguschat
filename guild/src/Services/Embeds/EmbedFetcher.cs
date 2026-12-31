// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Collections.Concurrent;
using System.Net;
using System.Net.Http.Headers;
using System.Text;
using System.Text.Json;
using System.Threading.RateLimiting;
using Binguschat.Guild.Configuration;
using Binguschat.Guild.Models.Responses;
using Binguschat.Guild.Services.Core;

namespace Binguschat.Guild.Services.Embeds;

/// <summary>
/// What reading a page gave: its preview, if any, and whether the answer can be trusted for as long as a
/// preview (null: until then, ask again after <c>RetryAfter</c>).
/// </summary>
public sealed record FetchedEmbed(EmbedResponse? Embed, TimeSpan? RetryAfter);

/// <summary>
/// Reads pages for their previews. Requests are small, connect only to public addresses, and back off from
/// sites that ask for it.
/// </summary>
public sealed class EmbedFetcher : IDisposable
{
    public const string UserAgent = "binguschat";

    public const int MaxPageBytes = 2 * 1024 * 1024;
    public const int MaxRedirects = 5;
    public const int MaxRequestsPerSitePerMinute = 30;

    // Something about the page: gone, private or refused.
    private static readonly TimeSpan RefusedRetry = TimeSpan.FromHours(1);

    // Something about the moment: a timeout or a server error.
    private static readonly TimeSpan FailedRetry = TimeSpan.FromMinutes(10);

    private static readonly TimeSpan MaxPause = TimeSpan.FromHours(8);
    private static readonly TimeSpan RequestTimeout = TimeSpan.FromSeconds(10);

    private readonly HttpClient client;
    private readonly string xApi;
    private readonly TimeProvider time;

    private readonly ConcurrentDictionary<string, DateTimeOffset> paused = new(StringComparer.Ordinal);

    private readonly PartitionedRateLimiter<string> sites = PartitionedRateLimiter.Create<string, string>(host =>
        RateLimitPartition.GetFixedWindowLimiter(host, _ => new FixedWindowRateLimiterOptions
        {
            PermitLimit = MaxRequestsPerSitePerMinute,
            Window = TimeSpan.FromMinutes(1)
        }));

    static EmbedFetcher()
    {
        Encoding.RegisterProvider(CodePagesEncodingProvider.Instance);
    }

    public EmbedFetcher(AppConfig config, HttpMessageHandler handler, TimeProvider time)
    {
        xApi = config.Embeds.FxembedApi;
        this.time = time;

        client = new HttpClient(handler) { Timeout = Timeout.InfiniteTimeSpan };
        client.DefaultRequestHeaders.UserAgent.ParseAdd(UserAgent);
    }

    public static SocketsHttpHandler CreateHandler() => new()
    {
        AllowAutoRedirect = false,
        UseCookies = false,
        UseProxy = false,
        AutomaticDecompression = DecompressionMethods.All,
        ConnectTimeout = TimeSpan.FromSeconds(5),
        PooledConnectionLifetime = TimeSpan.FromMinutes(2),
        MaxConnectionsPerServer = 2,
        MaxResponseHeadersLength = 64,
        ConnectCallback = (context, cancellationToken) => CheckedConnections.ConnectAsync(context.DnsEndPoint, [], cancellationToken)
    };

    /// <summary>
    /// Reads the preview of a canonical URL. Never throws for anything the site does. Null when the site must
    /// be left alone for now.
    /// </summary>
    public async Task<FetchedEmbed?> FetchAsync(Uri url, CancellationToken cancellationToken)
    {
        using var timeout = CancellationTokenSource.CreateLinkedTokenSource(cancellationToken);
        timeout.CancelAfter(RequestTimeout);

        try
        {
            return await FollowAsync(url, timeout.Token);
        }
        catch (Exception error) when (error is HttpRequestException or IOException or InvalidDataException or JsonException ||
            (error is OperationCanceledException && !cancellationToken.IsCancellationRequested))
        {
            return new FetchedEmbed(null, FailedRetry);
        }
    }

    private async Task<FetchedEmbed?> FollowAsync(Uri url, CancellationToken cancellationToken)
    {
        for (int redirects = 0; redirects <= MaxRedirects; redirects++)
        {
            if (EmbedLinks.XPostId(url) is { } post)
            {
                return xApi.Length == 0 ? new FetchedEmbed(null, null) : await ReadPostAsync(post, cancellationToken);
            }

            if (!MayAsk(url.IdnHost))
            {
                return null;
            }

            using var request = new HttpRequestMessage(HttpMethod.Get, url);
            request.Headers.Accept.ParseAdd("text/html, application/xhtml+xml;q=0.9");
            request.Headers.AcceptLanguage.ParseAdd("en, *;q=0.5");

            using var response = await client.SendAsync(request, HttpCompletionOption.ResponseHeadersRead, cancellationToken);

            if (response.StatusCode is HttpStatusCode.MovedPermanently or HttpStatusCode.Found or HttpStatusCode.SeeOther
                or HttpStatusCode.TemporaryRedirect or HttpStatusCode.PermanentRedirect)
            {
                if (response.Headers.Location is not { } location || !Uri.TryCreate(url, location, out var target) ||
                    EmbedLinks.Canonicalize(target.AbsoluteUri) is not { } next)
                {
                    return new FetchedEmbed(null, null);
                }

                url = next;
                continue;
            }

            if (Refusal(url.IdnHost, response) is { } refused)
            {
                return refused;
            }

            if (response.Content.Headers.ContentType is not { MediaType: "text/html" or "application/xhtml+xml" } type)
            {
                return new FetchedEmbed(null, null);
            }

            return new FetchedEmbed(OpenGraph.Read(await ReadHeadAsync(response, type, cancellationToken), url), null);
        }

        return new FetchedEmbed(null, null);
    }

    // FxEmbed's API: https://docs.fxembed.com/api/introduction
    private async Task<FetchedEmbed?> ReadPostAsync(string post, CancellationToken cancellationToken)
    {
        var url = new Uri($"{xApi}/2/status/{post}");

        if (!MayAsk(url.IdnHost))
        {
            return null;
        }

        using var response = await client.GetAsync(url, HttpCompletionOption.ResponseHeadersRead, cancellationToken);

        if (Refusal(url.IdnHost, response) is { } refused)
        {
            return refused;
        }

        await using var body = await response.Content.ReadAsStreamAsync(cancellationToken);
        var (bytes, whole) = await ReadAsync(body, _ => false, cancellationToken);

        if (!whole)
        {
            return new FetchedEmbed(null, RefusedRetry);
        }

        using var document = JsonDocument.Parse(bytes);

        // Errors may come as 200, with the real status inside.
        return XPost.Read(document.RootElement) is { } embed ? new FetchedEmbed(embed, null) : new FetchedEmbed(null, RefusedRetry);
    }

    private FetchedEmbed? Refusal(string host, HttpResponseMessage response)
    {
        if (response.IsSuccessStatusCode)
        {
            return null;
        }

        int status = (int)response.StatusCode;

        if (status is not (429 or 503))
        {
            return new FetchedEmbed(null, status >= 500 ? FailedRetry : RefusedRetry);
        }

        var now = time.GetUtcNow();
        var asked = response.Headers.RetryAfter is { } retry ? retry.Delta ?? retry.Date - now : null;
        var pause = asked is { } wait && wait > FailedRetry ? (wait < MaxPause ? wait : MaxPause) : FailedRetry;

        // A busy server speaks for itself; too many requests is about us.
        if (status == 429 || asked is not null)
        {
            Pause(host, now + pause);
        }

        return new FetchedEmbed(null, pause);
    }

    private void Pause(string host, DateTimeOffset until)
    {
        var now = time.GetUtcNow();

        foreach (var (other, end) in paused)
        {
            if (end <= now)
            {
                paused.TryRemove(other, out _);
            }
        }

        paused[host] = until;
    }

    private bool MayAsk(string host)
    {
        if (paused.TryGetValue(host, out var until) && until > time.GetUtcNow())
        {
            return false;
        }

        using var lease = sites.AttemptAcquire(host);
        return lease.IsAcquired;
    }

    // The tags are in the head, so reading stops at its end.
    private static async Task<string> ReadHeadAsync(HttpResponseMessage response, MediaTypeHeaderValue type, CancellationToken cancellationToken)
    {
        await using var body = await response.Content.ReadAsStreamAsync(cancellationToken);
        var (bytes, _) = await ReadAsync(body, added => added.IndexOf("</head"u8) >= 0, cancellationToken);

        return EncodingOf(type.CharSet, bytes).GetString(bytes);
    }

    private static async Task<(byte[] Bytes, bool Whole)> ReadAsync(
        Stream body, Func<ReadOnlySpan<byte>, bool> enough, CancellationToken cancellationToken)
    {
        const int Overlap = 16;

        using var read = new MemoryStream();
        var buffer = new byte[32 * 1024];

        while (read.Length < MaxPageBytes)
        {
            int count = await body.ReadAsync(buffer, cancellationToken);

            if (count == 0)
            {
                return (read.ToArray(), true);
            }

            int from = Math.Max(0, (int)read.Length - Overlap);
            read.Write(buffer, 0, count);

            if (enough(read.GetBuffer().AsSpan(from, (int)read.Length - from)))
            {
                break;
            }
        }

        return (read.ToArray(), false);
    }

    private static Encoding EncodingOf(string? charset, byte[] page)
    {
        charset ??= CharsetIn(page);

        try
        {
            return charset is null ? Encoding.UTF8 : Encoding.GetEncoding(charset.Trim('"', '\'', ' '));
        }
        catch (ArgumentException)
        {
            return Encoding.UTF8;
        }
    }

    private static string? CharsetIn(byte[] page)
    {
        var start = Encoding.Latin1.GetString(page, 0, Math.Min(page.Length, 1024));
        int at = start.IndexOf("charset=", StringComparison.OrdinalIgnoreCase);

        if (at < 0)
        {
            return null;
        }

        var value = start[(at + "charset=".Length)..].TrimStart('"', '\'');
        int end = value.AsSpan().IndexOfAny("\"' />;");
        return end < 0 ? null : value[..end];
    }

    public void Dispose()
    {
        client.Dispose();
        sites.Dispose();
    }
}
