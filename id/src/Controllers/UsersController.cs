// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Id.Http;
using Binguschat.Id.Models.Responses;
using Binguschat.Id.Services.Domain;
using Microsoft.AspNetCore.Authorization;
using Microsoft.AspNetCore.Mvc;
using Microsoft.AspNetCore.RateLimiting;
using Microsoft.Net.Http.Headers;

namespace Binguschat.Id.Controllers;

[ApiController]
[AllowAnonymous]
[Route("api/v1/users")]
public sealed class UsersController(PublicProfileService profiles) : ControllerBase
{
    /// <summary>Returns an account's public profile; unknown, deleted and suspended accounts are indistinguishable.</summary>
    [HttpGet("{id:guid}")]
    [EnableRateLimiting(AnonymousLimits.Policy)]
    [ProducesResponseType<PublicProfileResponse>(StatusCodes.Status200OK)]
    [ProducesResponseType(StatusCodes.Status304NotModified)]
    [ProducesResponseType<ErrorResponse>(StatusCodes.Status404NotFound)]
    [ProducesResponseType<ErrorResponse>(StatusCodes.Status429TooManyRequests)]
    public async Task<IActionResult> GetAsync(Guid id, CancellationToken cancellationToken)
    {
        var result = await profiles.GetAsync(id, cancellationToken);

        if (result.Error is { } error)
        {
            return ApiResults.Failure(HttpContext, error);
        }

        var entityTag = new EntityTagHeaderValue($"\"{result.Value!.ProfileVersion}\"");
        Response.Headers.CacheControl = "public, max-age=60";
        Response.Headers.ETag = entityTag.ToString();

        if (Request.GetTypedHeaders().IfNoneMatch.Any(candidate => candidate.Compare(entityTag, useStrongComparison: false)))
        {
            return StatusCode(StatusCodes.Status304NotModified);
        }

        return Ok(result.Value);
    }
}
