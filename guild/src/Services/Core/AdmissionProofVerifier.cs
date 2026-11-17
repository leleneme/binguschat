// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Text;
using System.Text.Json;
using Binguschat.Guild.Configuration;
using Binguschat.Guild.Http;
using Binguschat.Guild.Models;
using Jose;

namespace Binguschat.Guild.Services.Core;

public sealed record ProofProfile(string Username, string DisplayName, string Bio, string? Avatar);

/// <summary>A verified admission proof. Only produced after the signature and every claim check pass.</summary>
public sealed record AdmissionProof(
    string Issuer,
    Guid Subject,
    string Challenge,
    DateTimeOffset IssuedAt,
    long SecurityGeneration,
    long ProfileVersion,
    ProofProfile Profile)
{
    public override string ToString() => "AdmissionProof[credentials redacted]";
}

public sealed record ProofVerification(AdmissionProof? Proof, ApiFailure? Failure);

/// <summary>Validates admission proofs exactly as the ID protocol specifies (ID spec §5).</summary>
public sealed class AdmissionProofVerifier(AppConfig config, IssuerPolicy policy, IssuerDiscovery discovery)
{
    public const int MaxProofLength = 8192;
    public const string ProofType = "binguschat-guild-admission+jwt";
    public const int MaxLifetimeSeconds = 300;
    public const int ClockSkewSeconds = 30;

    private static readonly JwtSettings Settings = new JwtSettings().RegisterJws("Ed25519", new Ed25519Algorithm());

    private static readonly ApiFailure Invalid = new(400, "invalid_proof", "Admission proof is invalid or expired");
    private static readonly ApiFailure Untrusted = new(403, "issuer_not_trusted", "This guild does not accept identities from that issuer");
    private static readonly ApiFailure Unavailable = new(503, "issuer_unavailable", "The issuer's keys could not be retrieved; try again later");

    public async Task<ProofVerification> VerifyAsync(string proof, CancellationToken cancellationToken)
    {
        if (proof.Length > MaxProofLength || proof.Split('.') is not [var headerPart, var payloadPart, var signaturePart] ||
            !Base64Url.TryDecode(headerPart, out var headerJson) || !Base64Url.TryDecode(payloadPart, out var payloadJson) ||
            !Base64Url.TryDecode(signaturePart, out var signature) || signature.Length != 64)
        {
            return Fail(Invalid);
        }

        // Header parameters are exact: any extra parameter (jku, jwk, crit, ...) rejects the proof.
        var header = Deserialize<ProofHeader>(headerJson, StrictJson.Exact);

        if (header is not { Alg: "Ed25519", Typ: ProofType, Kid: { Length: > 0 and <= 128 } kid })
        {
            return Fail(Invalid);
        }

        var claims = Deserialize<ProofClaims>(payloadJson, StrictJson.Extensible);

        if (claims?.Iss is not { } issuer || !InputRules.IsCanonicalOrigin(issuer))
        {
            return Fail(Invalid);
        }

        // Policy comes before any network request, so blocked or unlisted issuers are never fetched.
        if (!policy.IsTrusted(issuer))
        {
            return Fail(Untrusted);
        }

        NSec.Cryptography.PublicKey? key;

        try
        {
            key = await discovery.FindKeyAsync(issuer, kid, cancellationToken);
        }
        catch (IssuerUnavailableException)
        {
            return Fail(Unavailable);
        }

        if (key is null || !SignatureValid(proof, key))
        {
            return Fail(Invalid);
        }

        var verified = Validate(claims, issuer, DateTimeOffset.UtcNow);
        return verified is null ? Fail(Invalid) : new ProofVerification(verified, null);
    }

    private static bool SignatureValid(string proof, NSec.Cryptography.PublicKey key)
    {
        try
        {
            JWT.Decode(proof, key, Settings);
            return true;
        }
        catch (Exception error) when (error is IntegrityException or JoseException or ArgumentException or FormatException)
        {
            return false;
        }
    }

    private AdmissionProof? Validate(ProofClaims claims, string issuer, DateTimeOffset now)
    {
        if (claims.Aud != config.Origin || !Guid.TryParseExact(claims.Sub, "D", out var subject) ||
            claims.Sub != subject.ToString() || !InputRules.IsSecret(claims.Challenge) ||
            claims.Jti is not { Length: > 0 and <= 128 } || claims is not { Iat: { } iat, Exp: { } exp })
        {
            return null;
        }

        long current = now.ToUnixTimeSeconds();

        if (exp <= iat || exp - iat > MaxLifetimeSeconds || iat > current + ClockSkewSeconds || exp <= current - ClockSkewSeconds)
        {
            return null;
        }

        if (claims is not { SecurityGeneration: >= 0 and var generation, ProfileVersion: >= 0 and var version } ||
            ValidProfile(claims.Profile, issuer) is not { } profile)
        {
            return null;
        }

        return new AdmissionProof(issuer, subject, claims.Challenge!, DateTimeOffset.FromUnixTimeSeconds(iat),
            generation, version, profile);
    }

    private static ProofProfile? ValidProfile(ClaimsProfile? profile, string issuer)
    {
        if (profile is not { Username: { } username, DisplayName: { } displayName, Bio: { } bio })
        {
            return null;
        }

        bool valid = Text(username, 1, 32) && Text(displayName, 1, 64) && Text(bio, 0, 300);

        // Avatars must be served by the issuer itself; clients fetch them, so arbitrary hosts would allow tracking.
        if (profile.Avatar is { } avatar && (avatar.Length > 2048 || !avatar.StartsWith(issuer + "/", StringComparison.Ordinal) ||
            !Uri.TryCreate(avatar, UriKind.Absolute, out _)))
        {
            valid = false;
        }

        return valid ? new ProofProfile(username, displayName, bio, profile.Avatar) : null;
    }

    private static bool Text(string value, int min, int max) =>
        InputRules.ValidUnicode(value) && InputRules.Length(value) is var length && length >= min && length <= max;

    private static T? Deserialize<T>(byte[] json, JsonSerializerOptions options) where T : class
    {
        try
        {
            return JsonSerializer.Deserialize<T>(json, options);
        }
        catch (JsonException)
        {
            return null;
        }
    }

    private static ProofVerification Fail(ApiFailure failure) => new(null, failure);

    private sealed record ProofHeader(string? Alg, string? Typ, string? Kid);

    private sealed record ClaimsProfile(string? Username, string? DisplayName, string? Bio, string? Avatar);

    private sealed record ProofClaims(
        string? Iss,
        string? Sub,
        string? Aud,
        string? Challenge,
        string? Jti,
        long? Iat,
        long? Exp,
        long? SecurityGeneration,
        long? ProfileVersion,
        ClaimsProfile? Profile);
}
