// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Guild.Models.Responses;
using Binguschat.Guild.Services.Domain;
using Microsoft.AspNetCore.Mvc;

namespace Binguschat.Guild.Controllers;

[Route("api/v1/channels/{id:guid}/voice")]
public sealed class VoiceController(VoiceService voice) : MemberControllerBase
{
    /// <summary>The LiveKit URL and a 10-minute token to join a voice channel. Requires view_channel and connect.</summary>
    [HttpPost]
    [ProducesResponseType<VoiceJoinResponse>(StatusCodes.Status200OK)]
    public async Task<IActionResult> JoinAsync(Guid id, CancellationToken cancellationToken) =>
        Respond(await voice.JoinAsync(MemberId, id, cancellationToken));
}
