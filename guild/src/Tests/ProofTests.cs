// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Net;
using System.Text.Json.Nodes;
using Binguschat.Guild.Configuration;
using NSec.Cryptography;
using Xunit;

namespace Binguschat.Guild.Tests;

public sealed class ProofTests
{
    private static TestApplication App => TestProgram.App;

    [Fact]
    public async Task Malformed_or_mismatched_proofs_are_rejected()
    {
        var issuer = App.Issuers.Create();
        var subject = Guid.NewGuid();
        await App.AddMemberAsync(issuer, subject);
        long now = DateTimeOffset.UtcNow.ToUnixTimeSeconds();
        var stranger = FakeIssuer.CreateKey();

        var cases = new Dictionary<string, Func<string, string>>
        {
            ["wrong audience"] = challenge => issuer.Proof(subject, challenge, edit: claims => claims["aud"] = "https://other.test"),
            ["audience array"] = challenge => issuer.Proof(subject, challenge, edit: claims => claims["aud"] = new JsonArray(TestApplication.Origin)),
            ["expired"] = challenge => issuer.Proof(subject, challenge, issuedAt: now - 400),
            ["issued in the future"] = challenge => issuer.Proof(subject, challenge, issuedAt: now + 120),
            ["lifetime over five minutes"] = challenge => issuer.Proof(subject, challenge, issuedAt: now, edit: claims => claims["exp"] = now + 301),
            ["extra header parameter"] = challenge => issuer.Proof(subject, challenge, editHeader: header => header["jku"] = "https://evil.test/keys"),
            ["wrong type"] = challenge => issuer.Proof(subject, challenge, editHeader: header => header["typ"] = "JWT"),
            ["algorithm none"] = challenge => issuer.Proof(subject, challenge, editHeader: header => header["alg"] = "none"),
            ["noncanonical subject"] = challenge => issuer.Proof(subject, challenge, edit: claims => claims["sub"] = subject.ToString().ToUpperInvariant()),
            ["avatar on another host"] = challenge => issuer.Proof(subject, challenge, edit: claims => claims["profile"]!["avatar"] = "https://tracker.test/a.png"),
            ["missing profile"] = challenge => issuer.Proof(subject, challenge, edit: claims => claims.Remove("profile")),
            ["string timestamp"] = challenge => issuer.Proof(subject, challenge, edit: claims => claims["iat"] = now.ToString()),
            ["wrong challenge format"] = challenge => issuer.Proof(subject, "short", edit: claims => claims["challenge"] = "short"),
            ["signed by another key"] = challenge => issuer.Proof(subject, challenge, signWith: stranger,
                editHeader: header => header["kid"] = FakeIssuer.KidOf(issuer.Key)),
            ["tampered payload"] = challenge => Tamper(issuer.Proof(subject, challenge)),
            ["duplicate claim"] = challenge => DuplicateAudience(issuer, subject, challenge, now)
        };

        foreach (var (name, build) in cases)
        {
            using var response = await App.CreateSessionAsync(build(await App.ChallengeAsync()));
            var body = await response.Content.ReadAsStringAsync();

            Assert.True(response.StatusCode == HttpStatusCode.BadRequest && body.Contains("\"invalid_proof\""),
                $"{name}: expected 400 invalid_proof, got {(int)response.StatusCode} {body}");
        }
    }

    [Fact]
    public async Task Untrusted_issuers_are_never_fetched_and_lose_existing_sessions()
    {
        var issuers = App.Config.Issuers;
        var trusted = App.Issuers.Create();
        var blocked = App.Issuers.Create();
        var subject = Guid.NewGuid();
        await App.AddMemberAsync(trusted, subject);
        await App.AddMemberAsync(blocked, subject);
        var session = await App.SignInAsync(trusted, subject);

        try
        {
            issuers.Blocked.Add(blocked.Origin);
            using (var rejected = await App.CreateSessionAsync(blocked.Proof(subject, await App.ChallengeAsync())))
            {
                await TestApplication.ExpectAsync(rejected, HttpStatusCode.Forbidden, "issuer_not_trusted");
            }

            Assert.Equal(0, blocked.Fetches);

            // Allowlist mode: an unlisted issuer is untrusted, including for sessions it already has.
            issuers.Mode = "allowlist";
            using var client = App.Client(session.Token);
            using (var existing = await client.GetAsync("/api/v1/auth/sessions"))
            {
                await TestApplication.ExpectAsync(existing, HttpStatusCode.Forbidden, "issuer_not_trusted");
            }

            issuers.Allowed.Add(trusted.Origin);
            using var allowed = await client.GetAsync("/api/v1/auth/sessions");
            await TestApplication.ExpectAsync(allowed, HttpStatusCode.OK);
        }
        finally
        {
            issuers.Mode = "open";
            issuers.Allowed.Clear();
            issuers.Blocked.Clear();
        }
    }

    [Fact]
    public async Task Key_rotation_refreshes_discovery_once_and_unknown_keys_are_rate_limited()
    {
        var issuer = App.Issuers.Create();
        var subjects = Enumerable.Range(0, 5).Select(_ => Guid.NewGuid()).ToArray();

        foreach (var member in subjects)
        {
            await App.AddMemberAsync(issuer, member);
        }

        var subject = subjects[0];

        // Concurrent first sign-ins (by different members) share a single discovery request.
        var first = await Task.WhenAll(subjects.Select(async member =>
            await App.CreateSessionAsync(issuer.Proof(member, await App.ChallengeAsync()))));
        foreach (var response in first)
        {
            await TestApplication.ExpectAsync(response, HttpStatusCode.Created);
        }

        Assert.Equal(1, issuer.Fetches);

        // Within a minute of the last fetch, an unpublished key ID does not trigger another fetch...
        issuer.Rotate();
        using (var early = await App.CreateSessionAsync(issuer.Proof(subject, await App.ChallengeAsync())))
        {
            await TestApplication.ExpectAsync(early, HttpStatusCode.BadRequest, "invalid_proof");
        }

        Assert.Equal(1, issuer.Fetches);

        // ...but after it, one refresh picks up the rotated key.
        App.DiscoveryClock.Offset += TimeSpan.FromMinutes(2);
        await App.SignInAsync(issuer, subject);
        Assert.Equal(2, issuer.Fetches);

        // A key the issuer never published fails without another fetch inside the refresh interval.
        var unknown = FakeIssuer.CreateKey();

        for (int attempt = 0; attempt < 3; attempt++)
        {
            using var rejected = await App.CreateSessionAsync(issuer.Proof(subject, await App.ChallengeAsync(), signWith: unknown));
            await TestApplication.ExpectAsync(rejected, HttpStatusCode.BadRequest, "invalid_proof");
        }

        Assert.Equal(2, issuer.Fetches);

        foreach (var response in first)
        {
            response.Dispose();
        }
    }

    [Fact]
    public async Task Bad_discovery_responses_make_the_issuer_unavailable()
    {
        var wrongIssuer = App.Issuers.Create();
        wrongIssuer.DocumentOverride = wrongIssuer.Document().Replace(wrongIssuer.Origin, "https://someone-else.test");

        var redirecting = App.Issuers.Create();
        redirecting.Status = HttpStatusCode.Found;

        var badKid = App.Issuers.Create();
        badKid.DocumentOverride = badKid.Document().Replace(FakeIssuer.KidOf(badKid.Key), "not-the-thumbprint");

        foreach (var issuer in new[] { wrongIssuer, redirecting, badKid })
        {
            var subject = Guid.NewGuid();
            await App.AddMemberAsync(issuer, subject);

            using var response = await App.CreateSessionAsync(issuer.Proof(subject, await App.ChallengeAsync()));
            await TestApplication.ExpectAsync(response, HttpStatusCode.ServiceUnavailable, "issuer_unavailable");
        }
    }

    [Fact]
    public async Task Pinned_issuers_accept_only_their_pinned_keys()
    {
        var issuer = App.Issuers.Create();
        var subject = Guid.NewGuid();
        await App.AddMemberAsync(issuer, subject);
        var pin = new PinnedIssuer { Origin = issuer.Origin, Keys = [FakeIssuer.KidOf(FakeIssuer.CreateKey())] };
        App.Config.Issuers.Pinned.Add(pin);

        try
        {
            using var response = await App.CreateSessionAsync(issuer.Proof(subject, await App.ChallengeAsync()));
            await TestApplication.ExpectAsync(response, HttpStatusCode.BadRequest, "invalid_proof");
        }
        finally
        {
            App.Config.Issuers.Pinned.Remove(pin);
        }
    }

    private static string Tamper(string proof)
    {
        var parts = proof.Split('.');
        var payload = parts[1].ToCharArray();
        payload[10] = payload[10] == 'A' ? 'B' : 'A';
        return $"{parts[0]}.{new string(payload)}.{parts[2]}";
    }

    // System.Text.Json writers refuse duplicate keys, so build the payload text directly.
    private static string DuplicateAudience(FakeIssuer issuer, Guid subject, string challenge, long now)
    {
        var header = $"{{\"alg\":\"Ed25519\",\"typ\":\"binguschat-guild-admission+jwt\",\"kid\":\"{FakeIssuer.KidOf(issuer.Key)}\"}}";
        var payload = $"{{\"iss\":\"{issuer.Origin}\",\"sub\":\"{subject}\",\"aud\":\"https://other.test\",\"aud\":\"{TestApplication.Origin}\"," +
            $"\"challenge\":\"{challenge}\",\"jti\":\"j\",\"iat\":{now},\"exp\":{now + 300},\"security_generation\":0," +
            "\"profile_version\":1,\"profile\":{\"username\":\"a\",\"display_name\":\"A\",\"bio\":\"\",\"avatar\":null}}";
        return FakeIssuer.Sign(header, payload, issuer.Key);
    }
}
