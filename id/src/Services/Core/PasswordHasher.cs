// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Security.Cryptography;
using System.Text;
using Konscious.Security.Cryptography;

namespace Binguschat.Id.Services.Core;

public sealed class PasswordHasher : IDisposable
{
    private const string Prefix = "$argon2id$v=19$m=65536,t=3,p=1$";

    private readonly SemaphoreSlim slots = new(2);
    private readonly string dummyHash;

    public PasswordHasher()
    {
        dummyHash = HashCoreAsync(Secrets.Generate()).GetAwaiter().GetResult();
    }

    public async Task<string?> HashAsync(string value)
    {
        if (!slots.Wait(0))
        {
            return null;
        }

        try
        {
            return await HashCoreAsync(value);
        }
        finally
        {
            slots.Release();
        }
    }

    // Null means capacity exhaustion; a missing hash does dummy verification and returns false.
    public async Task<bool?> VerifyAsync(string value, string? encoded)
    {
        if (!slots.Wait(0))
        {
            return null;
        }

        try
        {
            bool supported = encoded is { Length: <= 256 } && encoded.StartsWith(Prefix, StringComparison.Ordinal);
            var hash = supported ? encoded! : dummyHash;
            var parts = hash[Prefix.Length..].Split('$');

            if (parts.Length != 2)
            {
                return false;
            }

            var salt = Decode(parts[0]);
            var expected = Decode(parts[1]);

            if (salt.Length is < 16 or > 128 || expected.Length != 32)
            {
                return false;
            }

            var actual = await DeriveAsync(value, salt);
            bool valid = CryptographicOperations.FixedTimeEquals(actual, expected);

            CryptographicOperations.ZeroMemory(actual);
            return supported && valid;
        }
        catch (FormatException)
        {
            return false;
        }
        finally
        {
            slots.Release();
        }
    }

    private static async Task<string> HashCoreAsync(string value)
    {
        var salt = RandomNumberGenerator.GetBytes(16);
        var digest = await DeriveAsync(value, salt);
        var result = Prefix + Encode(salt) + "$" + Encode(digest);

        CryptographicOperations.ZeroMemory(digest);
        return result;
    }

    private static async Task<byte[]> DeriveAsync(string value, byte[] salt)
    {
        var bytes = Encoding.UTF8.GetBytes(value);

        try
        {
            using var argon = new Argon2id(bytes)
            {
                Salt = salt,
                MemorySize = 65536,
                Iterations = 3,
                DegreeOfParallelism = 1
            };

            return await argon.GetBytesAsync(32);
        }
        finally
        {
            CryptographicOperations.ZeroMemory(bytes);
        }
    }

    private static string Encode(byte[] value) => Convert.ToBase64String(value).TrimEnd('=');

    private static byte[] Decode(string value)
    {
        int paddedLength = (value.Length + 3) / 4 * 4;
        return Convert.FromBase64String(value.PadRight(paddedLength, '='));
    }

    public void Dispose() => slots.Dispose();
}
