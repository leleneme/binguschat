// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Guild.Models.Responses;
using Binguschat.Guild.Services.Domain;
using Microsoft.AspNetCore.Mvc;

namespace Binguschat.Guild.Controllers;

[Route("api/v1/snapshot")]
public sealed class SnapshotController(SnapshotService snapshots) : MemberControllerBase
{
    /// <summary>
    /// Guild, your permissions, visible channels and roles, with the cursor they reflect. Then connect to
    /// the event socket with <c>after</c> = that cursor. Members and message history are paged separately.
    /// </summary>
    [HttpGet]
    [ProducesResponseType<SnapshotResponse>(StatusCodes.Status200OK)]
    public async Task<IActionResult> GetAsync(CancellationToken cancellationToken) =>
        Respond(await snapshots.GetAsync(MemberId, cancellationToken));
}
