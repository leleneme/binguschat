// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Security.Claims;
using Binguschat.Guild.Http;
using Binguschat.Guild.Http.Authentication;
using Binguschat.Guild.Models;
using Binguschat.Guild.Models.Requests;
using Binguschat.Guild.Models.Responses;
using Binguschat.Guild.Services.Domain;
using Binguschat.Guild.Services.Events;
using Binguschat.Guild.Services.Presence;
using Microsoft.AspNetCore.Authorization;
using Microsoft.AspNetCore.Mvc;
using Microsoft.AspNetCore.RateLimiting;

namespace Binguschat.Guild.Controllers;

[ApiController]
[Authorize]
[Route("api/v1/auth")]
public sealed class AuthController(ChallengeService challenges, GuildSessionService sessions, EventHub hub, PresenceTracker presence) : ControllerBase
{
    private static readonly ApiFailure ChallengesBusy = new(503, "service_busy", "Too many outstanding challenges; try again shortly");
    private static readonly ApiFailure SessionNotFound = new(404, "session_not_found", "Session not found");

    private Guid MemberId => Guid.Parse(User.FindFirstValue(ClaimTypes.NameIdentifier)!);

    private Guid SessionId => Guid.Parse(User.FindFirstValue(GuildSessionHandler.SessionIdClaim)!);

    /// <summary>Creates a five-minute, single-use admission challenge.</summary>
    [AllowAnonymous]
    [EnableRateLimiting(AnonymousLimits.Policy)]
    [HttpPost("challenges")]
    [ProducesResponseType<ChallengeResponse>(StatusCodes.Status200OK)]
    public async Task<IActionResult> CreateChallengeAsync(CancellationToken cancellationToken)
    {
        var challenge = await challenges.CreateAsync(cancellationToken);
        return challenge is null ? ApiResults.Failure(HttpContext, ChallengesBusy) : Ok(challenge);
    }

    /// <summary>Redeems an admission proof for a new guild session, joining first if needed. The token is returned only here.</summary>
    [AllowAnonymous]
    [EnableRateLimiting(AnonymousLimits.Policy)]
    [HttpPost("sessions")]
    [ServiceFilter<ValidationFilter<CreateSessionRequest>>]
    [ProducesResponseType<GuildSessionResponse>(StatusCodes.Status201Created)]
    public async Task<IActionResult> CreateSessionAsync(CreateSessionRequest request, CancellationToken cancellationToken)
    {
        var result = await sessions.CreateAsync(request.Proof!, request.Invite, cancellationToken);
        return Respond(result, StatusCodes.Status201Created);
    }

    /// <summary>Extends the current session's inactivity deadline.</summary>
    [HttpPost("sessions/renew")]
    [ProducesResponseType<GuildSessionResponse>(StatusCodes.Status200OK)]
    public async Task<IActionResult> RenewAsync(CancellationToken cancellationToken) =>
        Respond(await sessions.RenewAsync(SessionId, cancellationToken), StatusCodes.Status200OK);

    /// <summary>Resets identity freshness with a fresh proof. Works up to seven days past the hard deadline.</summary>
    [AllowIdentityRecovery]
    [HttpPost("sessions/revalidate")]
    [ServiceFilter<ValidationFilter<ProofRequest>>]
    [ProducesResponseType<GuildSessionResponse>(StatusCodes.Status200OK)]
    public async Task<IActionResult> RevalidateAsync(ProofRequest request, CancellationToken cancellationToken)
    {
        var result = await sessions.RevalidateAsync(MemberId, SessionId, request.Proof!, cancellationToken);
        return Respond(result, StatusCodes.Status200OK);
    }

    /// <summary>Lists the member's active sessions, without secrets.</summary>
    [HttpGet("sessions")]
    [ProducesResponseType<IReadOnlyList<SessionSummaryResponse>>(StatusCodes.Status200OK)]
    public async Task<IReadOnlyList<SessionSummaryResponse>> ListAsync(CancellationToken cancellationToken) =>
        await sessions.ListAsync(MemberId, SessionId, cancellationToken);

    /// <summary>Revokes one of the member's sessions; revoking the current one logs out.</summary>
    [HttpDelete("sessions/{id:guid}")]
    public async Task<IActionResult> RevokeAsync(Guid id, CancellationToken cancellationToken)
    {
        if (!await sessions.RevokeAsync(MemberId, id, cancellationToken))
        {
            return ApiResults.Failure(HttpContext, SessionNotFound);
        }

        // A revoked session's event socket closes immediately rather than at the next sweep.
        hub.CloseSession(id, EventCloseCodes.InvalidSession, "invalid_session");
        presence.EndSession(id);
        return NoContent();
    }

    private IActionResult Respond(Outcome<GuildSessionResponse> result, int status) =>
        result.Failure is { } failure
            ? ApiResults.Failure(HttpContext, failure)
            : StatusCode(status, result.Value);
}
