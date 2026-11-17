// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Collections.Concurrent;
using System.Net;
using System.Net.Http.Headers;
using System.Net.Sockets;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;
using NSec.Cryptography;

namespace Binguschat.Guild.Services.Core;

public sealed class IssuerUnavailableException(string reason) : Exception(reason);

public sealed record IssuerKeys(IReadOnlyDictionary<string, PublicKey> Keys, DateTimeOffset FetchedAt);

/// <summary>
/// Fetches and caches issuer signing keys from /.well-known/binguschat-id. Fetches are bounded,
/// never follow redirects, and connect only to addresses checked by <see cref="NetworkRules"/>.
/// </summary>
public sealed class IssuerDiscovery : IDisposable
{
    public const int MaxDocumentBytes = 64 * 1024;
    public const int MaxKeys = 8;
    public const int MaxIssuers = 1000;

    private static readonly TimeSpan CacheLifetime = TimeSpan.FromHours(1);
    private static readonly TimeSpan UnknownKeyRefreshInterval = TimeSpan.FromMinutes(1);
    private static readonly TimeSpan FailureRetryInterval = TimeSpan.FromSeconds(10);
    private static readonly TimeSpan RequestTimeout = TimeSpan.FromSeconds(10);

    private readonly HttpClient client;
    private readonly IssuerPolicy policy;
    private readonly TimeProvider time;
    private readonly ILogger<IssuerDiscovery> logger;
    private readonly ConcurrentDictionary<string, Entry> entries = new(StringComparer.Ordinal);
    private readonly SemaphoreSlim fetches = new(4);

    public IssuerDiscovery(IssuerPolicy policy, HttpMessageHandler handler, TimeProvider time, ILogger<IssuerDiscovery> logger)
    {
        this.policy = policy;
        this.time = time;
        this.logger = logger;
        client = new HttpClient(handler) { Timeout = Timeout.InfiniteTimeSpan };
    }

    /// <summary>
    /// Returns the issuer's key with this ID, or null if the issuer does not publish it. An unknown key ID
    /// causes at most one refresh per issuer per minute, shared by concurrent callers.
    /// </summary>
    public async Task<PublicKey?> FindKeyAsync(string issuer, string kid, CancellationToken cancellationToken)
    {
        var entry = GetEntry(issuer);
        var now = time.GetUtcNow();
        var seen = entry.Keys;

        if (seen is not null && now - seen.FetchedAt < CacheLifetime)
        {
            if (seen.Keys.TryGetValue(kid, out var cached))
            {
                return cached;
            }

            if (now - entry.LastAttempt < UnknownKeyRefreshInterval)
            {
                return null;
            }
        }

        var keys = await RefreshAsync(issuer, entry, seen, cancellationToken);
        return keys.Keys.GetValueOrDefault(kid);
    }

    private Entry GetEntry(string issuer)
    {
        if (entries.TryGetValue(issuer, out var existing))
        {
            return existing;
        }

        if (entries.Count >= MaxIssuers)
        {
            var now = time.GetUtcNow();

            foreach (var (key, entry) in entries)
            {
                if (entry.Keys is null || now - entry.Keys.FetchedAt >= CacheLifetime)
                {
                    entries.TryRemove(key, out _);
                }
            }

            if (entries.Count >= MaxIssuers)
            {
                throw new IssuerUnavailableException("Issuer cache is full");
            }
        }

        return entries.GetOrAdd(issuer, _ => new Entry());
    }

    private async Task<IssuerKeys> RefreshAsync(string issuer, Entry entry, IssuerKeys? seen, CancellationToken cancellationToken)
    {
        if (!await entry.Gate.WaitAsync(RequestTimeout, cancellationToken))
        {
            throw new IssuerUnavailableException("Timed out waiting for another discovery request");
        }

        try
        {
            var now = time.GetUtcNow();

            // Another caller refreshed while this one waited: share its result instead of fetching again.
            if (entry.Keys is { } current && !ReferenceEquals(current, seen) && now - current.FetchedAt < CacheLifetime)
            {
                return current;
            }

            if (entry.LastFailed && now - entry.LastAttempt < FailureRetryInterval)
            {
                throw new IssuerUnavailableException("Discovery failed recently");
            }

            entry.LastAttempt = now;

            try
            {
                var keys = await FetchAsync(issuer, cancellationToken);
                entry.Keys = keys;
                entry.LastFailed = false;
                return keys;
            }
            catch (Exception error) when (!cancellationToken.IsCancellationRequested && error is not IssuerUnavailableException)
            {
                entry.LastFailed = true;
                logger.LogWarning("Discovery for issuer {Issuer} failed ({Type})", issuer, error.GetType().Name);
                throw new IssuerUnavailableException("Discovery failed");
            }
            catch (IssuerUnavailableException)
            {
                entry.LastFailed = true;
                throw;
            }
        }
        finally
        {
            entry.Gate.Release();
        }
    }

    private async Task<IssuerKeys> FetchAsync(string issuer, CancellationToken cancellationToken)
    {
        if (!await fetches.WaitAsync(RequestTimeout, cancellationToken))
        {
            throw new IssuerUnavailableException("Too many concurrent discovery requests");
        }

        try
        {
            using var timeout = CancellationTokenSource.CreateLinkedTokenSource(cancellationToken);
            timeout.CancelAfter(RequestTimeout);

            using var request = new HttpRequestMessage(HttpMethod.Get, new Uri(issuer + "/.well-known/binguschat-id"));
            request.Headers.Accept.Add(new MediaTypeWithQualityHeaderValue("application/json"));

            using var response = await client.SendAsync(request, HttpCompletionOption.ResponseHeadersRead, timeout.Token);

            // Redirects are never followed: a 3xx is a failure like any other non-200 status.
            if (response.StatusCode != HttpStatusCode.OK)
            {
                throw new InvalidDataException($"Discovery returned status {(int)response.StatusCode}");
            }

            var body = await ReadBoundedAsync(response.Content, timeout.Token);
            return Parse(issuer, body, policy.PinnedKeys(issuer), time.GetUtcNow());
        }
        finally
        {
            fetches.Release();
        }
    }

    private static async Task<byte[]> ReadBoundedAsync(HttpContent content, CancellationToken cancellationToken)
    {
        if (content.Headers.ContentLength > MaxDocumentBytes)
        {
            throw new InvalidDataException("Discovery document is too large");
        }

        await using var stream = await content.ReadAsStreamAsync(cancellationToken);
        using var buffer = new MemoryStream();
        var chunk = new byte[8192];
        int count;

        while ((count = await stream.ReadAsync(chunk, cancellationToken)) > 0)
        {
            if (buffer.Length + count > MaxDocumentBytes)
            {
                throw new InvalidDataException("Discovery document is too large");
            }

            buffer.Write(chunk, 0, count);
        }

        return buffer.ToArray();
    }

    internal static IssuerKeys Parse(string issuer, byte[] json, IReadOnlyList<string>? pinnedKeys, DateTimeOffset fetchedAt)
    {
        var document = JsonSerializer.Deserialize<IssuerDocument>(json, StrictJson.Extensible)
            ?? throw new InvalidDataException("Discovery document is empty");

        if (document.Issuer != issuer || document.ProtocolVersion != 1 || document.Keys is not { Count: >= 1 and <= MaxKeys })
        {
            throw new InvalidDataException("Discovery document has the wrong issuer, version or key count");
        }

        var keys = new Dictionary<string, PublicKey>(StringComparer.Ordinal);

        foreach (var key in document.Keys)
        {
            if (key is not { Kty: "OKP", Crv: "Ed25519", Alg: "Ed25519", Kid: { } kid, X: { } x } ||
                key.Use is not (null or "sig") || !Base64Url.TryDecode(x, out var raw) || raw.Length != 32)
            {
                throw new InvalidDataException("Discovery document contains an unsupported key");
            }

            // The key ID must be the key's own RFC 7638 thumbprint, so a key ID always names one key.
            if (kid != Thumbprint(x) || keys.ContainsKey(kid))
            {
                throw new InvalidDataException("Discovery document key ID does not match its key");
            }

            if (pinnedKeys is null || pinnedKeys.Contains(kid, StringComparer.Ordinal))
            {
                keys.Add(kid, PublicKey.Import(SignatureAlgorithm.Ed25519, raw, KeyBlobFormat.RawPublicKey));
            }
        }

        return new IssuerKeys(keys, fetchedAt);
    }

    // RFC 7638/8037: required OKP members in lexicographic order, without whitespace.
    public static string Thumbprint(string x) =>
        Base64Url.Encode(SHA256.HashData(Encoding.UTF8.GetBytes($"{{\"crv\":\"Ed25519\",\"kty\":\"OKP\",\"x\":\"{x}\"}}")));

    /// <summary>The production handler: no proxy, cookies or redirects, and only checked addresses.</summary>
    public static SocketsHttpHandler CreateHandler(IssuerPolicy policy) => new()
    {
        AllowAutoRedirect = false,
        UseCookies = false,
        UseProxy = false,
        AutomaticDecompression = DecompressionMethods.None,
        ConnectTimeout = TimeSpan.FromSeconds(5),
        PooledConnectionLifetime = TimeSpan.FromMinutes(2),
        MaxResponseHeadersLength = 16,
        ConnectCallback = (context, cancellationToken) => ConnectAsync(policy, context, cancellationToken)
    };

    private static async ValueTask<Stream> ConnectAsync(
        IssuerPolicy policy, SocketsHttpConnectionContext context, CancellationToken cancellationToken)
    {
        var origin = context.InitialRequestMessage.RequestUri!.GetLeftPart(UriPartial.Authority);
        var networks = policy.PrivateNetworksFor(origin);
        var addresses = await Dns.GetHostAddressesAsync(context.DnsEndPoint.Host, cancellationToken);

        // Resolve once and connect to exactly the checked addresses, so DNS rebinding cannot swap them.
        if (addresses.Length == 0 || !addresses.All(address => NetworkRules.IsPermitted(address, networks)))
        {
            throw new HttpRequestException("Issuer resolves to an address that is not permitted");
        }

        var socket = new Socket(SocketType.Stream, ProtocolType.Tcp) { NoDelay = true };

        try
        {
            await socket.ConnectAsync(addresses, context.DnsEndPoint.Port, cancellationToken);
            return new NetworkStream(socket, ownsSocket: true);
        }
        catch
        {
            socket.Dispose();
            throw;
        }
    }

    public void Dispose()
    {
        client.Dispose();
        fetches.Dispose();
    }

    private sealed class Entry
    {
        public readonly SemaphoreSlim Gate = new(1);
        public volatile IssuerKeys? Keys;
        private long lastAttemptTicks;
        public bool LastFailed;

        // Read outside the gate, so stored as ticks for atomic access.
        public DateTimeOffset LastAttempt
        {
            get => new(Volatile.Read(ref lastAttemptTicks), TimeSpan.Zero);
            set => Volatile.Write(ref lastAttemptTicks, value.UtcTicks);
        }
    }

    private sealed record IssuerDocument(string? Issuer, int? ProtocolVersion, IReadOnlyList<IssuerKey>? Keys);

    private sealed record IssuerKey(string? Kid, string? Kty, string? Crv, string? Alg, string? Use, string? X);
}
