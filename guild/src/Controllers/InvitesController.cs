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

[Route("api/v1/invites")]
public sealed class InvitesController(InviteService invites) : MemberControllerBase
{
    /// <summary>Lists usable invites, without their codes. Requires manage_invites.</summary>
    [HttpGet]
    [ProducesResponseType<IReadOnlyList<InviteResponse>>(StatusCodes.Status200OK)]
    public async Task<IActionResult> ListAsync(CancellationToken cancellationToken) =>
        Respond(await invites.ListAsync(MemberId, cancellationToken));

    /// <summary>Creates an invite; the code is shown only in this response. Requires manage_invites.</summary>
    [HttpPost]
    [ServiceFilter<ValidationFilter<CreateInviteRequest>>]
    [ProducesResponseType<CreatedInviteResponse>(StatusCodes.Status200OK)]
    public async Task<IActionResult> CreateAsync(CreateInviteRequest request, CancellationToken cancellationToken) =>
        Respond(await invites.CreateAsync(MemberId, request, cancellationToken));

    [HttpDelete("{id:guid}")]
    public async Task<IActionResult> RevokeAsync(Guid id, CancellationToken cancellationToken) =>
        RespondNoContent(await invites.RevokeAsync(MemberId, id, cancellationToken));
}
