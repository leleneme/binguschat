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

    public bool FailReads { get; set; }
    public int Count => content.Count;

    public async Task<string> PutAsync(string pool, string id, Stream input, CancellationToken cancellationToken = default)
    {
        using var buffer = new MemoryStream();
        await input.CopyToAsync(buffer, cancellationToken);
        content[(pool, id)] = buffer.ToArray();
        return $"fs:{pool}:{id}";
    }

    public Task<Stream?> ReadAsync(string pool, string id, CancellationToken cancellationToken = default)
    {
        cancellationToken.ThrowIfCancellationRequested();

        if (FailReads)
        {
            throw new IOException("Simulated storage outage");
        }

        return Task.FromResult(content.TryGetValue((pool, id), out var bytes) ? (Stream)new MemoryStream(bytes, writable: false) : null);
    }

    public Task DeleteAsync(string pool, string id, CancellationToken cancellationToken = default)
    {
        cancellationToken.ThrowIfCancellationRequested();
        content.TryRemove((pool, id), out _);
        return Task.CompletedTask;
    }
}
