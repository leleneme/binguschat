// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Security.Claims;
using Binguschat.Guild.Http;
using Binguschat.Guild.Http.Authentication;
using Binguschat.Guild.Models.Requests;
using Binguschat.Guild.Models.Responses;
using Binguschat.Guild.Services.Presence;
using Microsoft.AspNetCore.Mvc;

namespace Binguschat.Guild.Controllers;

[Route("api/v1/presence")]
public sealed class PresenceController(PresenceTracker presence) : MemberControllerBase
{
    /// <summary>Every member who is online, idle or on do not disturb; anyone missing is offline.</summary>
    [HttpGet]
    [ProducesResponseType<IReadOnlyList<PresenceResponse>>(StatusCodes.Status200OK)]
    public IReadOnlyList<PresenceResponse> List() =>
        presence.List().Select(item => new PresenceResponse(item.MemberId, item.Status)).ToList();

    /// <summary>
    /// Reports this session's status: <c>online</c>, <c>idle</c>, <c>dnd</c>, <c>invisible</c> (shown as offline) or
    /// <c>offline</c> (ends the lease). It holds for the returned lease; report again before it runs out.
    /// </summary>
    [HttpPut]
    [ServiceFilter<ValidationFilter<PresenceRequest>>]
    [ProducesResponseType<PresenceLeaseResponse>(StatusCodes.Status200OK)]
    public PresenceLeaseResponse Report(PresenceRequest request)
    {
        var sessionId = Guid.Parse(User.FindFirstValue(GuildSessionHandler.SessionIdClaim)!);
        presence.Report(sessionId, MemberId, request.Status!);

        return new PresenceLeaseResponse((int)PresenceTracker.Lease.TotalSeconds);
    }
}
