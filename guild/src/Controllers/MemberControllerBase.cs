// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Security.Claims;
using Binguschat.Guild.Http;
using Binguschat.Guild.Models;
using Microsoft.AspNetCore.Authorization;
using Microsoft.AspNetCore.Mvc;

namespace Binguschat.Guild.Controllers;

/// <summary>Controllers for authenticated members. Authorization itself is checked in domain services.</summary>
[ApiController]
[Authorize]
public abstract class MemberControllerBase : ControllerBase
{
    protected Guid MemberId => Guid.Parse(User.FindFirstValue(ClaimTypes.NameIdentifier)!);

    protected IActionResult Respond<T>(Outcome<T> result) =>
        result.Failure is { } failure ? ApiResults.Failure(HttpContext, failure) : Ok(result.Value);

    protected IActionResult RespondNoContent<T>(Outcome<T> result) =>
        result.Failure is { } failure ? ApiResults.Failure(HttpContext, failure) : NoContent();
}
