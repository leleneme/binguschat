// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Guild.Models.Responses;
using Binguschat.Guild.Services.Domain;
using Microsoft.AspNetCore.Mvc;

namespace Binguschat.Guild.Controllers;

[Route("api/v1/search")]
public sealed class SearchController(SearchService search) : MemberControllerBase
{
    /// <summary>
    /// Searches messages in channels you can read, newest first. Repeat <c>author_id</c>, <c>channel_id</c>
    /// or <c>mentions</c> to match any of several values. <c>has</c> is <c>attachment</c> or <c>image</c>;
    /// <c>from</c>/<c>until</c> bound the send time. Page with <c>before</c> = the last result's cursor.
    /// </summary>
    [HttpGet("messages")]
    [ProducesResponseType<IReadOnlyList<MessageResponse>>(StatusCodes.Status200OK)]
    public async Task<IActionResult> MessagesAsync(
        [FromQuery] string? q,
        [FromQuery(Name = "author_id")] Guid[]? authors,
        [FromQuery(Name = "channel_id")] Guid[]? channels,
        [FromQuery(Name = "mentions")] Guid[]? mentions,
        [FromQuery] string? has,
        [FromQuery] DateTimeOffset? from,
        [FromQuery] DateTimeOffset? until,
        [FromQuery] long? before,
        [FromQuery] int limit = 25,
        CancellationToken cancellationToken = default) =>
        Respond(await search.SearchAsync(MemberId,
            new MessageSearch(q, authors ?? [], channels ?? [], mentions ?? [], has, from, until, before, limit), cancellationToken));
}
