// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Guild.Http;
using Binguschat.Guild.Services.Domain;
using Microsoft.AspNetCore.Mvc;
using Microsoft.Net.Http.Headers;

namespace Binguschat.Guild.Controllers;

public sealed class GuildIconsController(GuildService guild) : MemberControllerBase
{
    private static readonly ApiFailure IconNotFound = new(404, "icon_not_found", "Icon not found");

    /// <summary>Returns the guild's current icon, addressed by its hash. Requires an active member's session.</summary>
    [HttpGet("icons/{hash}.webp")]
    [ProducesResponseType(StatusCodes.Status200OK)]
    [ProducesResponseType(StatusCodes.Status304NotModified)]
    public async Task<IActionResult> GetAsync(string hash, CancellationToken cancellationToken)
    {
        if (await guild.OpenIconAsync(hash, cancellationToken) is not { } content)
        {
            return ApiResults.Failure(HttpContext, IconNotFound);
        }

        // The content never changes for a hash, but only members may keep a copy.
        Response.Headers.CacheControl = "private, max-age=31536000, immutable";
        Response.Headers["X-Content-Type-Options"] = "nosniff";

        return File(content, "image/webp", lastModified: null, entityTag: new EntityTagHeaderValue($"\"{hash}\""));
    }
}
