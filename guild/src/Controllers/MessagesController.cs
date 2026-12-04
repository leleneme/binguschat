// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Guild.Http;
using Binguschat.Guild.Models.Requests;
using Binguschat.Guild.Models.Responses;
using Binguschat.Guild.Services.Domain;
using Microsoft.AspNetCore.Mvc;

namespace Binguschat.Guild.Controllers;

[Route("api/v1/channels/{channelId:guid}/messages")]
public sealed class MessagesController(MessageService messages) : MemberControllerBase
{
    /// <summary>
    /// History. Without cursors: the latest messages, newest first. <c>before</c>: older messages, newest first.
    /// <c>after</c>: newer messages, oldest first. Requires view_channel and read_history.
    /// </summary>
    [HttpGet]
    [ProducesResponseType<IReadOnlyList<MessageResponse>>(StatusCodes.Status200OK)]
    public async Task<IActionResult> ListAsync(Guid channelId, [FromQuery] long? before, [FromQuery] long? after,
        [FromQuery] int limit = 50, CancellationToken cancellationToken = default) =>
        Respond(await messages.ListAsync(MemberId, channelId, before, after, limit, cancellationToken));

    /// <summary>
    /// Sends a message: <c>201</c> when created, <c>200</c> with the original when retried with the same
    /// client_message_id and content. Requires view_channel and send_messages.
    /// </summary>
    [HttpPost]
    [ServiceFilter<ValidationFilter<SendMessageRequest>>]
    [ProducesResponseType<MessageResponse>(StatusCodes.Status201Created)]
    public async Task<IActionResult> SendAsync(Guid channelId, SendMessageRequest request, CancellationToken cancellationToken)
    {
        var result = await messages.SendAsync(MemberId, channelId, request, cancellationToken);

        return result.Failure is { } failure
            ? ApiResults.Failure(HttpContext, failure)
            : StatusCode(result.Value!.Created ? StatusCodes.Status201Created : StatusCodes.Status200OK, result.Value.Message);
    }

    /// <summary>Edits your own message; <c>expected_revision</c> must match its current revision.</summary>
    [HttpPatch("{messageId:guid}")]
    [ServiceFilter<ValidationFilter<EditMessageRequest>>]
    [ProducesResponseType<MessageResponse>(StatusCodes.Status200OK)]
    public async Task<IActionResult> EditAsync(Guid channelId, Guid messageId, EditMessageRequest request, CancellationToken cancellationToken) =>
        Respond(await messages.EditAsync(MemberId, channelId, messageId, request, cancellationToken));

    /// <summary>Deletes a message, leaving a tombstone. Your own, or a lower-ranked member's with manage_messages.</summary>
    [HttpDelete("{messageId:guid}")]
    public async Task<IActionResult> DeleteAsync(Guid channelId, Guid messageId, CancellationToken cancellationToken) =>
        RespondNoContent(await messages.DeleteAsync(MemberId, channelId, messageId, cancellationToken));

    /// <summary>
    /// Adds your reaction with <c>emoji</c> (one emoji, URL-encoded). Adding it again changes nothing.
    /// Requires view_channel, read_history and send_messages.
    /// </summary>
    [HttpPut("{messageId:guid}/reactions/{emoji}")]
    public async Task<IActionResult> AddReactionAsync(Guid channelId, Guid messageId, string emoji, CancellationToken cancellationToken) =>
        RespondNoContent(await messages.ReactAsync(MemberId, channelId, messageId, emoji, true, cancellationToken));

    /// <summary>Removes your reaction with <c>emoji</c>; removing one you do not have changes nothing.</summary>
    [HttpDelete("{messageId:guid}/reactions/{emoji}")]
    public async Task<IActionResult> RemoveReactionAsync(Guid channelId, Guid messageId, string emoji, CancellationToken cancellationToken) =>
        RespondNoContent(await messages.ReactAsync(MemberId, channelId, messageId, emoji, false, cancellationToken));
}
