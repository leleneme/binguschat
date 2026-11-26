// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

namespace Binguschat.Id.Services.Core;

public interface IBlobStorage
{
    /// <summary>Stores content and returns its provider-qualified reference.</summary>
    /// <remarks>The caller owns the input stream. Replacing an existing ID publishes the complete new content.</remarks>
    Task<string> PutAsync(string pool, string id, Stream content, CancellationToken cancellationToken = default);

    /// <summary>Deletes a blob; missing blobs are ignored.</summary>
    Task DeleteAsync(string pool, string id, CancellationToken cancellationToken = default);

    /// <summary>Opens a blob for reading, or returns null when it does not exist.</summary>
    /// <remarks>The caller must dispose the returned stream.</remarks>
    Task<Stream?> ReadAsync(string pool, string id, CancellationToken cancellationToken = default);

    /// <summary>Builds the provider-qualified reference that <see cref="PutAsync"/> returns for a blob.</summary>
    string GetReference(string pool, string id);

    /// <summary>Splits a reference built by <see cref="GetReference"/>; false when it belongs to another provider.</summary>
    bool TryParseReference(string reference, out string pool, out string id);

    /// <summary>Returns a local file path for zero-copy serving, or null when the blob is missing or has none.</summary>
    string? GetPhysicalPath(string pool, string id) => null;

    /// <summary>Gives access to avatar shard scanning, or null when the provider does not support it.</summary>
    IBlobScanSource? ScanSource => null;
}

public interface IBlobScanSource
{
    /// <summary>Enumerates one avatar shard without following symbolic links.</summary>
    IEnumerator<string> EnumerateAvatarShard(int shard);

    AvatarBlobFile? DescribeAvatarFile(int shard, string path);

    DateTimeOffset? GetLastWriteTime(string pool, string id);
}
