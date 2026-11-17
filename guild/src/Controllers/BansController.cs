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

[Route("api/v1/bans")]
public sealed class BansController(BanService bans) : MemberControllerBase
{
    /// <summary>Lists bans. Requires ban_members.</summary>
    [HttpGet]
    [ProducesResponseType<IReadOnlyList<BanResponse>>(StatusCodes.Status200OK)]
    public async Task<IActionResult> ListAsync(CancellationToken cancellationToken) =>
        Respond(await bans.ListAsync(MemberId, cancellationToken));

    /// <summary>Bans a lower-ranked member or former member, ending their membership. Requires ban_members.</summary>
    [HttpPut("{memberId:guid}")]
    [ServiceFilter<ValidationFilter<BanRequest>>]
    public async Task<IActionResult> BanAsync(Guid memberId, BanRequest request, CancellationToken cancellationToken) =>
        RespondNoContent(await bans.BanAsync(MemberId, memberId, request.Reason, cancellationToken));

    [HttpDelete("{memberId:guid}")]
    public async Task<IActionResult> UnbanAsync(Guid memberId, CancellationToken cancellationToken) =>
        RespondNoContent(await bans.UnbanAsync(MemberId, memberId, cancellationToken));
}
