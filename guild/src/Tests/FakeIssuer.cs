// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Net;
using System.Text;
using System.Text.Json;
using System.Text.Json.Nodes;
using Binguschat.Guild.Services.Core;
using NSec.Cryptography;

namespace Binguschat.Guild.Tests;

/// <summary>An in-memory ID issuer: real Ed25519 keys, a discovery document, and proof signing.</summary>
public sealed class FakeIssuer
{
    private int fetches;

    public FakeIssuer(string origin)
    {
        Origin = origin;
        Key = CreateKey();
        Published = [Key];
    }

    public string Origin { get; }
    public Key Key { get; private set; }
    public List<Key> Published { get; }
    public HttpStatusCode Status { get; set; } = HttpStatusCode.OK;
    public string? DocumentOverride { get; set; }
    public int Fetches => Volatile.Read(ref fetches);

    public static Key CreateKey() => Key.Create(SignatureAlgorithm.Ed25519,
        new KeyCreationParameters { ExportPolicy = KeyExportPolicies.AllowPlaintextExport });

    public static string KidOf(Key key) => IssuerDiscovery.Thumbprint(Base64Url.Encode(key.PublicKey.Export(KeyBlobFormat.RawPublicKey)));

    /// <summary>Starts signing with a new key, published alongside the old one.</summary>
    public void Rotate()
    {
        Key = CreateKey();
        Published.Add(Key);
    }

    public string Document() => DocumentOverride ?? new JsonObject
    {
        ["issuer"] = Origin,
        ["protocol_version"] = 1,
        ["registration"] = "open",
        ["keys"] = new JsonArray([.. Published.Select(key => (JsonNode)new JsonObject
        {
            ["kid"] = KidOf(key),
            ["kty"] = "OKP",
            ["crv"] = "Ed25519",
            ["alg"] = "Ed25519",
            ["use"] = "sig",
            ["x"] = Base64Url.Encode(key.PublicKey.Export(KeyBlobFormat.RawPublicKey))
        })])
    }.ToJsonString();

    internal void CountFetch() => Interlocked.Increment(ref fetches);

    /// <summary>Builds a valid proof; <paramref name="edit"/> can change any claim before signing.</summary>
    public string Proof(
        Guid subject,
        string challenge,
        long generation = 0,
        long profileVersion = 1,
        long? issuedAt = null,
        Action<JsonObject>? edit = null,
        Action<JsonObject>? editHeader = null,
        Key? signWith = null)
    {
        long iat = issuedAt ?? DateTimeOffset.UtcNow.ToUnixTimeSeconds();

        var claims = new JsonObject
        {
            ["iss"] = Origin,
            ["sub"] = subject.ToString(),
            ["aud"] = TestApplication.Origin,
            ["challenge"] = challenge,
            ["jti"] = Secrets.Generate(),
            ["iat"] = iat,
            ["exp"] = iat + 300,
            ["security_generation"] = generation,
            ["profile_version"] = profileVersion,
            ["profile"] = new JsonObject
            {
                ["username"] = "romulo",
                ["display_name"] = "Rômulo",
                ["bio"] = "",
                ["avatar"] = $"{Origin}/avatars/abc.webp"
            }
        };

        var header = new JsonObject { ["alg"] = "Ed25519", ["typ"] = "binguschat-guild-admission+jwt", ["kid"] = KidOf(signWith ?? Key) };

        edit?.Invoke(claims);
        editHeader?.Invoke(header);

        return Sign(header.ToJsonString(), claims.ToJsonString(), signWith ?? Key);
    }

    /// <summary>Signs raw header and payload JSON, so tests can produce malformed but correctly signed proofs.</summary>
    public static string Sign(string headerJson, string payloadJson, Key key)
    {
        var input = Base64Url.Encode(Encoding.UTF8.GetBytes(headerJson)) + "." + Base64Url.Encode(Encoding.UTF8.GetBytes(payloadJson));
        var signature = SignatureAlgorithm.Ed25519.Sign(key, Encoding.ASCII.GetBytes(input));
        return input + "." + Base64Url.Encode(signature);
    }
}

/// <summary>Serves discovery for every <see cref="FakeIssuer"/> in place of the network.</summary>
public sealed class FakeIssuers : HttpMessageHandler
{
    private readonly Dictionary<string, FakeIssuer> issuers = new(StringComparer.Ordinal);
    private int next;

    public FakeIssuer Create()
    {
        var issuer = new FakeIssuer($"https://id-{Interlocked.Increment(ref next)}.test");

        lock (issuers)
        {
            issuers.Add(issuer.Origin, issuer);
        }

        return issuer;
    }

    protected override Task<HttpResponseMessage> SendAsync(HttpRequestMessage request, CancellationToken cancellationToken)
    {
        FakeIssuer? issuer;

        lock (issuers)
        {
            issuers.TryGetValue(request.RequestUri!.GetLeftPart(UriPartial.Authority), out issuer);
        }

        if (issuer is null || request.RequestUri!.AbsolutePath != "/.well-known/binguschat-id")
        {
            return Task.FromResult(new HttpResponseMessage(HttpStatusCode.NotFound));
        }

        issuer.CountFetch();

        var response = new HttpResponseMessage(issuer.Status);

        if (issuer.Status == HttpStatusCode.OK)
        {
            response.Content = new StringContent(issuer.Document(), Encoding.UTF8, "application/json");
        }
        else if ((int)issuer.Status is >= 300 and < 400)
        {
            response.Headers.Location = new Uri("https://elsewhere.test/.well-known/binguschat-id");
        }

        return Task.FromResult(response);
    }
}
