// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Guild.Database;
using Binguschat.Guild.Models.Responses;
using Microsoft.AspNetCore.Mvc;
using Microsoft.EntityFrameworkCore;

namespace Binguschat.Guild.Controllers;

[ApiController]
[Route("health")]
public sealed class HealthController(GuildDbContext db) : ControllerBase
{
    [HttpGet("live")]
    public ActionResult<HealthResponse> Live() => new HealthResponse("healthy");

    [HttpGet("ready")]
    public async Task<ActionResult<HealthResponse>> ReadyAsync(CancellationToken cancellationToken)
    {
        using var timeout = CancellationTokenSource.CreateLinkedTokenSource(cancellationToken);
        timeout.CancelAfter(TimeSpan.FromSeconds(2));

        try
        {
            var initialized = await db.GuildSettings.AnyAsync(guild => guild.Id == 1, timeout.Token);
            return StatusCode(initialized ? 200 : 503, new HealthResponse(initialized ? "healthy" : "unavailable"));
        }
        catch (Exception error) when (error is Npgsql.NpgsqlException or TimeoutException or OperationCanceledException)
        {
            return StatusCode(503, new HealthResponse("unavailable"));
        }
    }
}
