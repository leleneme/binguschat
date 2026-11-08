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
}
