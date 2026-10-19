// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Id.Models.Responses;
using Microsoft.AspNetCore.Mvc;

namespace Binguschat.Id.Controllers;

[ApiController]
[Route("hello")]
public sealed class SampleController : ControllerBase
{
    /// <summary>Returns a sample response to check that the service is running.</summary>
    [HttpGet]
    [ProducesResponseType<SampleResponse>(StatusCodes.Status200OK)]
    public ActionResult<SampleResponse> Get() => new SampleResponse("rainy", 16.1f);
}
