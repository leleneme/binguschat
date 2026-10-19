// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Id.Services.Core;
using Binguschat.Id.Services.Domain;
using Microsoft.AspNetCore.Authorization;
using Microsoft.AspNetCore.Mvc;
using Microsoft.Net.Http.Headers;

namespace Binguschat.Id.Controllers;

[ApiController]
[AllowAnonymous]
[Route("avatars")]
public sealed class AvatarsController(IBlobStorage blobs) : ControllerBase
{
    /// <summary>Returns a normalized public avatar as an immutable WebP image.</summary>
    [HttpGet("{hash}.webp")]
    [Produces("image/webp")]
    [ProducesResponseType(StatusCodes.Status200OK)]
    [ProducesResponseType(StatusCodes.Status304NotModified)]
    [ProducesResponseType(StatusCodes.Status404NotFound)]
    public async Task<IActionResult> GetAsync(string hash, CancellationToken cancellationToken)
    {
        if (hash.Length != 64 || !hash.All(character => character is >= '0' and <= '9' or >= 'a' and <= 'f'))
        {
            return NotFound();
        }

        var id = AvatarService.BlobId(hash);
        var entityTag = new EntityTagHeaderValue($"\"{hash}\"");
        FileResult result;

        if (blobs is FileSystemBlobStorage filesystem)
        {
            var path = filesystem.GetPhysicalPath("avatars", id);

            if (path is null)
            {
                return NotFound();
            }

            // PhysicalFile uses SendFileAsync while preserving MVC's conditional request handling.
            result = PhysicalFile(path, "image/webp", lastModified: null, entityTag: entityTag);
        }
        else
        {
            var stream = await blobs.ReadAsync("avatars", id, cancellationToken);

            if (stream is null)
            {
                return NotFound();
            }

            result = File(stream, "image/webp", lastModified: null, entityTag: entityTag);
        }

        Response.Headers.CacheControl = "public, max-age=31536000, immutable";
        return result;
    }
}
