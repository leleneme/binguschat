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

[Route("api/v1/members")]
public sealed class MembersController(MemberService members) : MemberControllerBase
{
    /// <summary>Active members ordered by ID. Pass the last ID seen as <c>after</c> for the next page.</summary>
    [HttpGet]
    public Task<IReadOnlyList<MemberResponse>> ListAsync([FromQuery] Guid? after, [FromQuery] int limit = 100,
        CancellationToken cancellationToken = default) => members.ListAsync(after, limit, cancellationToken);

    /// <summary>The current member, with effective permissions and the position of their highest role.</summary>
    [HttpGet("me")]
    [ProducesResponseType<SelfResponse>(StatusCodes.Status200OK)]
    public async Task<IActionResult> GetSelfAsync(CancellationToken cancellationToken) =>
        await members.GetSelfAsync(MemberId, cancellationToken) is { } self ? Ok(self) : ApiResults.Failure(HttpContext, GuildAdministration.MemberNotFound);

    [HttpGet("{id:guid}")]
    [ProducesResponseType<MemberResponse>(StatusCodes.Status200OK)]
    public async Task<IActionResult> GetAsync(Guid id, CancellationToken cancellationToken) =>
        await members.GetAsync(id, cancellationToken) is { } member ? Ok(member) : ApiResults.Failure(HttpContext, GuildAdministration.MemberNotFound);

    /// <summary>Leaves the guild: ends all sessions and removes roles. The owner cannot leave.</summary>
    [HttpDelete("me")]
    public async Task<IActionResult> LeaveAsync(CancellationToken cancellationToken) =>
        RespondNoContent(await members.LeaveAsync(MemberId, cancellationToken));

    /// <summary>Kicks a lower-ranked member. Requires kick_members. They may rejoin under the membership rules.</summary>
    [HttpDelete("{id:guid}")]
    public async Task<IActionResult> KickAsync(Guid id, CancellationToken cancellationToken) =>
        RespondNoContent(await members.KickAsync(MemberId, id, cancellationToken));

    /// <summary>Replaces a member's roles. Requires manage_roles; only roles below your highest can change.</summary>
    [HttpPut("{id:guid}/roles")]
    [ServiceFilter<ValidationFilter<SetMemberRolesRequest>>]
    [ProducesResponseType<MemberResponse>(StatusCodes.Status200OK)]
    public async Task<IActionResult> SetRolesAsync(Guid id, SetMemberRolesRequest request, CancellationToken cancellationToken) =>
        Respond(await members.SetRolesAsync(MemberId, id, request.RoleIds!, cancellationToken));
}
