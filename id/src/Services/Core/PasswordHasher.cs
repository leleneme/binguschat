// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Security.Cryptography;
using System.Text;
using Konscious.Security.Cryptography;

namespace Binguschat.Id.Services.Core;

public enum HashPriority
{
    // Credential checks for existing accounts, such as login and authenticated confirmations.
    High,

    // Cheap-to-trigger unauthenticated work, such as registration and verification codes.
    Low
}

public sealed class PasswordHasher : IDisposable
{
    private const string Prefix = "$argon2id$v=19$m=65536,t=3,p=1$";

    private const int Slots = 4;
    private const int LowPrioritySlots = 2;
    private static readonly TimeSpan QueueTimeout = TimeSpan.FromSeconds(4);

    // Every operation takes a shared slot; low priority must first take one of its own limited slots,
    // so low-priority floods can never occupy more than LowPrioritySlots and starve high priority.
    private readonly SemaphoreSlim slots = new(Slots);
    private readonly SemaphoreSlim lowPrioritySlots = new(LowPrioritySlots);
    private readonly string dummyHash;

    public PasswordHasher()
    {
        dummyHash = HashCoreAsync(Secrets.Generate()).GetAwaiter().GetResult();
    }

    public async Task<string?> HashAsync(string value, HashPriority priority = HashPriority.High)
    {
        if (!await AcquireAsync(priority))
        {
            return null;
        }

        try
        {
            return await HashCoreAsync(value);
        }
        finally
        {
            Release(priority);
        }
    }

    // Null means capacity exhaustion; a missing hash does dummy verification and returns false.
    public async Task<bool?> VerifyAsync(string value, string? encoded, HashPriority priority = HashPriority.High)
    {
        if (!await AcquireAsync(priority))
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
            Release(priority);
        }
    }

    // Waits up to QueueTimeout in total; false means capacity stayed exhausted.
    private async Task<bool> AcquireAsync(HashPriority priority)
    {
        var deadline = DateTimeOffset.UtcNow + QueueTimeout;

        if (priority == HashPriority.Low && !await lowPrioritySlots.WaitAsync(QueueTimeout))
        {
            return false;
        }

        var remaining = deadline - DateTimeOffset.UtcNow;

        if (await slots.WaitAsync(remaining > TimeSpan.Zero ? remaining : TimeSpan.Zero))
        {
            return true;
        }

        if (priority == HashPriority.Low)
        {
            lowPrioritySlots.Release();
        }

        return false;
    }

    private void Release(HashPriority priority)
    {
        slots.Release();

        if (priority == HashPriority.Low)
        {
            lowPrioritySlots.Release();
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

    public void Dispose()
    {
        slots.Dispose();
        lowPrioritySlots.Dispose();
    }
}
