// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Collections.Concurrent;
using Binguschat.Id.Services.Core;

namespace Binguschat.Id.Tests;

public sealed class MemoryBlobStorage : IBlobStorage
{
    private readonly ConcurrentDictionary<(string Pool, string Id), byte[]> content = new();

    public async Task<string> PutAsync(string pool, string id, Stream input, CancellationToken cancellationToken = default)
    {
        using var buffer = new MemoryStream();
        await input.CopyToAsync(buffer, cancellationToken);
        content[(pool, id)] = buffer.ToArray();
        return GetReference(pool, id);
    }

    public string GetReference(string pool, string id) => $"fs:{pool}:{id}";

    public bool TryParseReference(string reference, out string pool, out string id)
    {
        var parts = reference.Split(':', 3);

        if (parts is ["fs", var parsedPool, var parsedId])
        {
            pool = parsedPool;
            id = parsedId;
            return true;
        }

        pool = id = "";
        return false;
    }

    public Task<Stream?> ReadAsync(string pool, string id, CancellationToken cancellationToken = default)
    {
        cancellationToken.ThrowIfCancellationRequested();
        return Task.FromResult(content.TryGetValue((pool, id), out var bytes) ? (Stream)new MemoryStream(bytes, writable: false) : null);
    }

    public Task DeleteAsync(string pool, string id, CancellationToken cancellationToken = default)
    {
        cancellationToken.ThrowIfCancellationRequested();
        content.TryRemove((pool, id), out _);
        return Task.CompletedTask;
    }
}
