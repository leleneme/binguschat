// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Guild.Models.Responses;
using Binguschat.Guild.Services.Domain;
using Microsoft.AspNetCore.Mvc;

namespace Binguschat.Guild.Controllers;

[Route("api/v1/audit")]
public sealed class AuditController(AuditService audit) : MemberControllerBase
{
    /// <summary>The audit log, newest first. Pass the last ID seen as <c>before</c> for the next page. Requires manage_guild.</summary>
    [HttpGet]
    [ProducesResponseType<IReadOnlyList<AuditEntryResponse>>(StatusCodes.Status200OK)]
    public async Task<IActionResult> ListAsync([FromQuery] Guid? before, [FromQuery] int limit = AuditService.MaxPageSize,
        CancellationToken cancellationToken = default) =>
        Respond(await audit.ListAsync(MemberId, before, limit, cancellationToken));
}
