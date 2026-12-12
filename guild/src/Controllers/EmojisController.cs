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
using Microsoft.Net.Http.Headers;

namespace Binguschat.Guild.Controllers;

public sealed class EmojisController(EmojiService emojis) : MemberControllerBase
{
    /// <summary>All custom emojis of the guild, by name.</summary>
    [HttpGet("api/v1/emojis")]
    public Task<IReadOnlyList<EmojiResponse>> ListAsync(CancellationToken cancellationToken) => emojis.ListAsync(cancellationToken);

    /// <summary>
    /// Adds an emoji named <c>name</c> from a PNG, JPEG, WebP or GIF sent as the raw body. Requires manage_emojis.
    /// </summary>
    /// <remarks>Maximum 256 KiB. Stored as a WebP of at most 128x128, animated if the upload was.</remarks>
    [HttpPost("api/v1/emojis")]
    [RequestSizeLimit(GuildEmojiProcessor.MaxUploadBytes)]
    [ProducesResponseType<EmojiResponse>(StatusCodes.Status201Created)]
    public async Task<IActionResult> CreateAsync([FromQuery] string? name, CancellationToken cancellationToken)
    {
        var contentType = Request.ContentType?.Split(';', 2)[0].Trim().ToLowerInvariant();

        if (contentType is not ("image/png" or "image/jpeg" or "image/webp" or "image/gif"))
        {
            return ApiResults.Failure(HttpContext, GuildEmojiProcessor.UnsupportedImage);
        }

        var result = await emojis.CreateAsync(MemberId, name, Request.Body, contentType, cancellationToken);

        return result.Failure is { } failure
            ? ApiResults.Failure(HttpContext, failure)
            : StatusCode(StatusCodes.Status201Created, result.Value);
    }

    /// <summary>Renames an emoji. Requires manage_emojis.</summary>
    [HttpPatch("api/v1/emojis/{id:guid}")]
    [ProducesResponseType<EmojiResponse>(StatusCodes.Status200OK)]
    public async Task<IActionResult> RenameAsync(Guid id, RenameEmojiRequest request, CancellationToken cancellationToken) =>
        Respond(await emojis.RenameAsync(MemberId, id, request.Name, cancellationToken));

    /// <summary>Deletes an emoji. Requires manage_emojis.</summary>
    [HttpDelete("api/v1/emojis/{id:guid}")]
    public async Task<IActionResult> DeleteAsync(Guid id, CancellationToken cancellationToken) =>
        RespondNoContent(await emojis.DeleteAsync(MemberId, id, cancellationToken));

    /// <summary>Returns the image of an emoji, addressed by its hash. Requires an active member's session.</summary>
    [HttpGet("emojis/{hash}.webp")]
    [ProducesResponseType(StatusCodes.Status200OK)]
    [ProducesResponseType(StatusCodes.Status304NotModified)]
    public async Task<IActionResult> GetAsync(string hash, CancellationToken cancellationToken)
    {
        if (await emojis.OpenAsync(hash, cancellationToken) is not { } content)
        {
            return ApiResults.Failure(HttpContext, EmojiService.NotFound);
        }

        // The content never changes for a hash, but only members may keep a copy.
        Response.Headers.CacheControl = "private, max-age=31536000, immutable";
        Response.Headers["X-Content-Type-Options"] = "nosniff";

        return File(content, "image/webp", lastModified: null, entityTag: new EntityTagHeaderValue($"\"{hash}\""));
    }
}
