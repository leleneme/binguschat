// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Guild.Administration;
using Binguschat.Guild.Database;
using Binguschat.Guild.Http;
using Binguschat.Guild.Models.Requests;
using Binguschat.Guild.Models.Responses;
using Microsoft.AspNetCore.Mvc;
using Microsoft.EntityFrameworkCore;

namespace Binguschat.Guild.Controllers;

[ApiController]
[Route("control")]
public sealed class AdminController(GuildDbContext db, OwnerService owners) : ControllerBase
{
    [HttpGet("status")]
    public async Task<ActionResult<AdminStatusResponse>> StatusAsync(CancellationToken cancellationToken)
    {
        var guild = await db.GuildSettings.SingleAsync(cancellationToken);
        var owner = await db.Members.Where(member => member.Id == guild.OwnerMemberId)
            .Select(member => new OwnerResponse(member.Id, member.Issuer, member.Subject))
            .SingleOrDefaultAsync(cancellationToken);

        return new AdminStatusResponse(guild.GuildId, guild.Origin, guild.Name, owner);
    }

    [HttpPost("owner")]
    [ServiceFilter<ValidationFilter<SetOwnerRequest>>]
    public async Task<IActionResult> SetOwnerAsync(SetOwnerRequest request, CancellationToken cancellationToken)
    {
        var failure = await owners.SetAsync(request, cancellationToken);
        return failure is null ? NoContent() : ApiResults.Failure(HttpContext, failure);
    }
}
