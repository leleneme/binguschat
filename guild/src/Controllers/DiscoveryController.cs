// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.


using Binguschat.Guild.Models.Responses;
using Binguschat.Guild.Services.Core;
using Binguschat.Guild.Services.Domain;
using Microsoft.AspNetCore.Mvc;

namespace Binguschat.Guild.Controllers;

[ApiController]
[Route(".well-known/binguschat-guild")]
public sealed class DiscoveryController(GuildIdentity identity, SessionDeadlines deadlines) : ControllerBase
{
    public const int ProtocolVersion = 1;

    /// <summary>Publishes the guild's canonical origin, permanent ID, protocol version and admission settings.</summary>
    [HttpGet]
    [ProducesResponseType<DiscoveryResponse>(StatusCodes.Status200OK)]
    public ActionResult<DiscoveryResponse> Get()
    {
        // Built from the persisted identity, never from Host or forwarded headers: a request arriving
        // on an old or alternate domain still names the canonical origin, which is how migration works.
        Response.Headers.CacheControl = "public, max-age=300";
        return new DiscoveryResponse(identity.Origin, identity.GuildId, ProtocolVersion, identity.MembershipMode,
            SessionDeadlines.Freshness.Days, deadlines.Grace.Days);
    }
}
