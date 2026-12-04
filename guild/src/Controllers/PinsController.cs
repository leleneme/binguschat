// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Guild.Models.Responses;
using Binguschat.Guild.Services.Domain;
using Microsoft.AspNetCore.Mvc;

namespace Binguschat.Guild.Controllers;

[Route("api/v1/channels/{channelId:guid}/pins")]
public sealed class PinsController(MessageService messages) : MemberControllerBase
{
    /// <summary>
    /// The channel's pinned messages, newest pin first; <c>before</c> is the cursor of the last pin of the
    /// previous page. Requires view_channel and read_history.
    /// </summary>
    [HttpGet]
    [ProducesResponseType<IReadOnlyList<PinResponse>>(StatusCodes.Status200OK)]
    public async Task<IActionResult> ListAsync(Guid channelId, [FromQuery] long? before, [FromQuery] int limit = 50,
        CancellationToken cancellationToken = default) =>
        Respond(await messages.ListPinsAsync(MemberId, channelId, before, limit, cancellationToken));

    /// <summary>
    /// Pins a message, writing a pin entry into the channel. Pinning it again changes nothing.
    /// Requires view_channel, read_history and manage_messages.
    /// </summary>
    [HttpPut("{messageId:guid}")]
    public async Task<IActionResult> PinAsync(Guid channelId, Guid messageId, CancellationToken cancellationToken) =>
        RespondNoContent(await messages.PinAsync(MemberId, channelId, messageId, true, cancellationToken));

    /// <summary>Unpins a message; unpinning one that is not pinned changes nothing. Same permissions as pinning.</summary>
    [HttpDelete("{messageId:guid}")]
    public async Task<IActionResult> UnpinAsync(Guid channelId, Guid messageId, CancellationToken cancellationToken) =>
        RespondNoContent(await messages.PinAsync(MemberId, channelId, messageId, false, cancellationToken));
}
