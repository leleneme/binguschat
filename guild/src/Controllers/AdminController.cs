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
using Binguschat.Guild.Services.Domain;
using Microsoft.AspNetCore.Mvc;
using Microsoft.EntityFrameworkCore;

namespace Binguschat.Guild.Controllers;

[ApiController]
[Route("control")]
public sealed class AdminController(
    GuildDbContext db, OwnerService owners, ControlService control, InviteService invites, ChannelService channels) : ControllerBase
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

    [HttpPost("membership")]
    [ServiceFilter<ValidationFilter<SetMembershipRequest>>]
    public async Task<IActionResult> SetMembershipAsync(SetMembershipRequest request, CancellationToken cancellationToken)
    {
        var failure = await control.SetMembershipAsync(request.Mode!, cancellationToken);
        return failure is null ? NoContent() : ApiResults.Failure(HttpContext, failure);
    }

    [HttpPost("sessions/revoke")]
    [ServiceFilter<ValidationFilter<RevokeSessionsRequest>>]
    public async Task<IActionResult> RevokeSessionsAsync(RevokeSessionsRequest request, CancellationToken cancellationToken)
    {
        var result = await control.RevokeSessionsAsync(request.All ? null : request.MemberId, cancellationToken);
        return result.Failure is { } failure ? ApiResults.Failure(HttpContext, failure) : Ok(result.Value);
    }

    [HttpPost("channels")]
    [ServiceFilter<ValidationFilter<CreateChannelRequest>>]
    public async Task<IActionResult> CreateChannelAsync(CreateChannelRequest request, CancellationToken cancellationToken)
    {
        var result = await channels.CreateAsOperatorAsync(request, cancellationToken);
        return result.Failure is { } failure ? ApiResults.Failure(HttpContext, failure) : StatusCode(201, result.Value);
    }

    [HttpGet("channels/deleted")]
    public Task<List<DeletedChannelResponse>> DeletedChannelsAsync(CancellationToken cancellationToken) =>
        control.DeletedChannelsAsync(cancellationToken);

    [HttpPost("channels/{id:guid}/purge")]
    public async Task<IActionResult> PurgeChannelAsync(Guid id, CancellationToken cancellationToken) =>
        await control.RequestPurgeAsync(id, cancellationToken) is { } failure ? ApiResults.Failure(HttpContext, failure) : NoContent();

    [HttpGet("invites")]
    public Task<List<OperatorInviteResponse>> InvitesAsync([FromQuery] Guid? after, CancellationToken cancellationToken) =>
        invites.ListForOperatorAsync(after, cancellationToken);

    /// <summary>The code appears only in this response.</summary>
    [HttpPost("invites")]
    [ServiceFilter<ValidationFilter<CreateInviteRequest>>]
    public async Task<IActionResult> CreateInviteAsync(CreateInviteRequest request, CancellationToken cancellationToken)
    {
        var result = await invites.CreateAsOperatorAsync(request, cancellationToken);
        return result.Failure is { } failure ? ApiResults.Failure(HttpContext, failure) : StatusCode(201, result.Value);
    }

    [HttpDelete("invites/{id:guid}")]
    public async Task<IActionResult> RevokeInviteAsync(Guid id, CancellationToken cancellationToken)
    {
        var result = await invites.RevokeAsOperatorAsync(id, cancellationToken);
        return result.Failure is { } failure ? ApiResults.Failure(HttpContext, failure) : NoContent();
    }

    [HttpGet("issuers")]
    public Task<IssuerPolicyResponse> IssuersAsync(CancellationToken cancellationToken) => control.IssuersAsync(cancellationToken);

    [HttpGet("diagnostics")]
    public Task<DiagnosticsResponse> DiagnosticsAsync(CancellationToken cancellationToken) => control.DiagnosticsAsync(cancellationToken);
}
