// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Guild.Http;
using Binguschat.Guild.Models.Requests;
using Binguschat.Guild.Models.Responses;
using Binguschat.Guild.Services.Domain;
using Microsoft.AspNetCore.Mvc;

namespace Binguschat.Guild.Controllers;

[Route("api/v1/guild")]
public sealed class GuildController(GuildService guild) : MemberControllerBase
{
    /// <summary>Guild name, membership mode and owner.</summary>
    [HttpGet]
    public Task<GuildResponse> GetAsync(CancellationToken cancellationToken) => guild.GetAsync(cancellationToken);

    /// <summary>Renames the guild or changes its membership mode. Requires manage_guild.</summary>
    [HttpPatch]
    [ServiceFilter<ValidationFilter<UpdateGuildRequest>>]
    [ProducesResponseType<GuildResponse>(StatusCodes.Status200OK)]
    public async Task<IActionResult> UpdateAsync(UpdateGuildRequest request, CancellationToken cancellationToken) =>
        Respond(await guild.UpdateAsync(MemberId, request, cancellationToken));
}
