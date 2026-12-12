// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Guild.Http;
using Binguschat.Guild.Models.Requests;
using Binguschat.Guild.Models.Responses;
using Binguschat.Guild.Services.Core;
using Binguschat.Guild.Services.Domain;
using Microsoft.AspNetCore.Mvc;

namespace Binguschat.Guild.Controllers;

[Route("api/v1/guild")]
public sealed class GuildController(GuildService guild) : MemberControllerBase
{
    [HttpGet]
    public Task<GuildResponse> GetAsync(CancellationToken cancellationToken) => guild.GetAsync(cancellationToken);

    /// <summary>Renames the guild or changes its membership mode. Requires manage_guild.</summary>
    [HttpPatch]
    [ServiceFilter<ValidationFilter<UpdateGuildRequest>>]
    [ProducesResponseType<GuildResponse>(StatusCodes.Status200OK)]
    public async Task<IActionResult> UpdateAsync(UpdateGuildRequest request, CancellationToken cancellationToken) =>
        Respond(await guild.UpdateAsync(MemberId, request, cancellationToken));

    /// <summary>
    /// Replaces the guild icon with a square PNG, JPEG or WebP image sent as the raw body. Requires manage_guild.
    /// </summary>
    /// <remarks>Maximum 5 MiB and 16 megapixels. Stored as 500x500 lossless WebP.</remarks>
    [HttpPut("icon")]
    [RequestSizeLimit(GuildIconProcessor.MaxUploadBytes)]
    [ProducesResponseType<GuildResponse>(StatusCodes.Status200OK)]
    public async Task<IActionResult> SetIconAsync(CancellationToken cancellationToken)
    {
        var contentType = Request.ContentType?.Split(';', 2)[0].Trim().ToLowerInvariant();

        if (contentType is not ("image/png" or "image/jpeg" or "image/webp"))
        {
            return ApiResults.Failure(HttpContext, GuildIconProcessor.UnsupportedImage);
        }

        return Respond(await guild.SetIconAsync(MemberId, Request.Body, contentType, cancellationToken));
    }

    /// <summary>Removes the guild icon. Requires manage_guild.</summary>
    [HttpDelete("icon")]
    [ProducesResponseType<GuildResponse>(StatusCodes.Status200OK)]
    public async Task<IActionResult> RemoveIconAsync(CancellationToken cancellationToken) =>
        Respond(await guild.RemoveIconAsync(MemberId, cancellationToken));
}
