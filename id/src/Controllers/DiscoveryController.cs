// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Id.Configuration;
using Binguschat.Id.Http;
using Binguschat.Id.Models.Responses;
using Binguschat.Id.Services.Core;
using Microsoft.AspNetCore.Authorization;
using Microsoft.AspNetCore.Mvc;

namespace Binguschat.Id.Controllers;

[ApiController]
[AllowAnonymous]
[Route(".well-known/binguschat-id")]
public sealed class DiscoveryController(AppConfig config, SigningKeys keys) : ControllerBase
{
    /// <summary>Publishes the canonical issuer, registration policy and public signing keys.</summary>
    [HttpGet]
    [ProducesResponseType<DiscoveryResponse>(StatusCodes.Status200OK)]
    public ActionResult<DiscoveryResponse> Get()
    {
        Response.Headers.CacheControl = "public, max-age=3600";
        return new DiscoveryResponse(config.Issuer, ProtocolVersion.Current, config.Registration.Mode, keys.PublicKeys);
    }
}
