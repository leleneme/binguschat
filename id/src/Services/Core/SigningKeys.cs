// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Security.Cryptography;
using System.Text;
using System.Text.Json;
using Jose;
using Binguschat.Id.Models;
using Binguschat.Id.Configuration;
using Binguschat.Id.Models.Responses;
using NSec.Cryptography;

namespace Binguschat.Id.Services.Core;

public sealed class SigningKeys : IDisposable
{
    private readonly Key privateKey;
    private readonly JwtSettings jwtSettings = new JwtSettings().RegisterJws("Ed25519", new Ed25519Algorithm());
    private static readonly JsonSerializerOptions JsonOptions = new()
    {
        PropertyNamingPolicy = JsonNamingPolicy.SnakeCaseLower
    };

    public SigningKeyResponse ActiveKey { get; }
    public IReadOnlyList<SigningKeyResponse> PublicKeys { get; }

    public SigningKeys(AppConfig config)
    {
        var bytes = ReadPem(config.Signing.PrivateKey, "PRIVATE KEY");
        try
        {
            privateKey = Key.Import(SignatureAlgorithm.Ed25519, bytes, KeyBlobFormat.PkixPrivateKeyText);
        }
        finally
        {
            CryptographicOperations.ZeroMemory(bytes);
        }

        try
        {
            ActiveKey = Describe(privateKey.PublicKey);
            var keys = new List<SigningKeyResponse> { ActiveKey };
            foreach (var path in config.Signing.PublicKeys)
            {
                var publicBytes = ReadPem(path, "PUBLIC KEY");
                var key = PublicKey.Import(SignatureAlgorithm.Ed25519, publicBytes, KeyBlobFormat.PkixPublicKeyText);
                var description = Describe(key);
                if (keys.All(item => item.Kid != description.Kid))
                {
                    keys.Add(description);
                }
            }

            PublicKeys = keys.AsReadOnly();
        }
        catch
        {
            privateKey.Dispose();
            throw;
        }
    }

    internal string SignAdmission(GuildAdmissionClaims claims) => JWT.Encode(
        JsonSerializer.Serialize(claims, JsonOptions),
        privateKey,
        "Ed25519",
        extraHeaders: new Dictionary<string, object>
        {
            ["typ"] = "binguschat-guild-admission+jwt",
            ["kid"] = ActiveKey.Kid
        },
        settings: jwtSettings);

    private static SigningKeyResponse Describe(PublicKey key)
    {
        var x = Base64Url(key.Export(KeyBlobFormat.RawPublicKey));
        // RFC 7638/8037: required OKP members in lexicographic order, without whitespace.
        var canonical = Encoding.UTF8.GetBytes($"{{\"crv\":\"Ed25519\",\"kty\":\"OKP\",\"x\":\"{x}\"}}");
        var kid = Base64Url(SHA256.HashData(canonical));
        return new SigningKeyResponse(kid, "OKP", "Ed25519", "Ed25519", "sig", x);
    }

    private static byte[] ReadPem(string path, string label)
    {
        using var file = File.OpenRead(path);
        if (file.Length is 0 or > 16384)
        {
            throw new FormatException("Signing key file must contain one PEM key of at most 16 KiB");
        }

        var bytes = new byte[(int)file.Length];
        try
        {
            file.ReadExactly(bytes);
            // Inspect structure without creating a managed string containing the private key.
            var chars = new char[bytes.Length];
            try
            {
                int length = Encoding.UTF8.GetChars(bytes, chars);
                var pem = chars.AsSpan(0, length);
                if (!PemEncoding.TryFind(pem, out var fields) || !pem[fields.Label].SequenceEqual(label) ||
                    !pem[..fields.Location.Start.GetOffset(pem.Length)].Trim().IsEmpty ||
                    !pem[fields.Location.End.GetOffset(pem.Length)..].Trim().IsEmpty)
                {
                    throw new FormatException("Signing key file must contain exactly one PEM key of the expected type");
                }
            }
            finally
            {
                Array.Clear(chars);
            }

            return bytes;
        }
        catch
        {
            CryptographicOperations.ZeroMemory(bytes);
            throw;
        }
    }

    private static string Base64Url(byte[] bytes) =>
        Convert.ToBase64String(bytes).TrimEnd('=').Replace('+', '-').Replace('/', '_');

    public void Dispose() => privateKey.Dispose();
}
