// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Collections.Concurrent;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;
using Binguschat.Guild.Configuration;
using Jose;

namespace Binguschat.Guild.Services.Voice;

/// <summary>
/// Checks that a webhook came from the guild's LiveKit server: the Authorization header is a token signed with
/// the API secret (HS256) by the API key, carrying the SHA-256 of the request body. A webhook is handled once:
/// a copy sent again while its signature is valid is recognized.
/// </summary>
public sealed class LiveKitWebhookVerifier(AppConfig config)
{
    private static readonly TimeSpan Skew = TimeSpan.FromMinutes(1);

    // Bodies handled or being handled, until their signature expires.
    private readonly ConcurrentDictionary<string, DateTimeOffset> claimed = new();

    /// <summary>When the signature expires, or null when the webhook is not from the guild's LiveKit.</summary>
    public DateTimeOffset? Verify(string? authorization, ReadOnlySpan<byte> body, DateTimeOffset now)
    {
        string token = authorization?.StartsWith("Bearer ", StringComparison.OrdinalIgnoreCase) == true ? authorization[7..] : authorization ?? "";

        if (token.Length == 0)
        {
            return null;
        }

        try
        {
            string payload = JWT.Decode(token, Encoding.UTF8.GetBytes(config.Voice.ApiSecret), JwsAlgorithm.HS256);
            using var claims = JsonDocument.Parse(payload);
            var root = claims.RootElement;

            if (root.ValueKind != JsonValueKind.Object || Claim(root, "iss") != config.Voice.ApiKey)
            {
                return null;
            }

            // A signature without an expiry would stay replayable forever; LiveKit always sets one.
            if (Time(root, "exp") is not { } expires || expires + Skew < now || Time(root, "nbf") is { } notBefore && notBefore - Skew > now)
            {
                return null;
            }

            byte[] expected = Encoding.ASCII.GetBytes(Convert.ToBase64String(SHA256.HashData(body)));
            byte[] actual = Encoding.UTF8.GetBytes(Claim(root, "sha256") ?? "");

            return CryptographicOperations.FixedTimeEquals(expected, actual) ? expires + Skew : null;
        }
        catch (Exception error) when (error is JoseException or JsonException or ArgumentException or InvalidOperationException or FormatException)
        {
            return null;
        }
    }

    /// <summary>False when this body was already handled, or is being handled, and its signature has not expired.</summary>
    public bool TryClaim(ReadOnlySpan<byte> body, DateTimeOffset expires, DateTimeOffset now)
    {
        foreach (var (key, until) in claimed)
        {
            if (until < now)
            {
                claimed.TryRemove(key, out _);
            }
        }

        return claimed.TryAdd(Key(body), expires);
    }

    /// <summary>Lets a body whose handling failed be handled when LiveKit sends it again.</summary>
    public void Release(ReadOnlySpan<byte> body) => claimed.TryRemove(Key(body), out _);

    private static string Key(ReadOnlySpan<byte> body) => Convert.ToHexString(SHA256.HashData(body));

    private static string? Claim(JsonElement root, string name) =>
        root.TryGetProperty(name, out var value) && value.ValueKind == JsonValueKind.String ? value.GetString() : null;

    private static DateTimeOffset? Time(JsonElement root, string name) =>
        root.TryGetProperty(name, out var value) && value.ValueKind == JsonValueKind.Number && value.TryGetInt64(out long seconds)
            ? DateTimeOffset.FromUnixTimeSeconds(seconds)
            : null;
}
