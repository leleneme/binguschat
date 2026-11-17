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

[Route("api/v1/channels")]
public sealed class ChannelsController(ChannelService channels) : MemberControllerBase
{
    /// <summary>Channels you can see, in order, with your permissions in each (and overrides if you manage channels).</summary>
    [HttpGet]
    [ProducesResponseType<IReadOnlyList<ChannelResponse>>(StatusCodes.Status200OK)]
    public async Task<IActionResult> ListAsync(CancellationToken cancellationToken) =>
        Respond(await channels.ListAsync(MemberId, cancellationToken));

    /// <summary>Creates a text channel at the end of the list. Requires manage_channels.</summary>
    [HttpPost]
    [ServiceFilter<ValidationFilter<CreateChannelRequest>>]
    [ProducesResponseType<ChannelResponse>(StatusCodes.Status200OK)]
    public async Task<IActionResult> CreateAsync(CreateChannelRequest request, CancellationToken cancellationToken) =>
        Respond(await channels.CreateAsync(MemberId, request, cancellationToken));

    /// <summary>Renames, moves, sets the topic or slowmode of a channel. Requires manage_channels.</summary>
    [HttpPatch("{id:guid}")]
    [ServiceFilter<ValidationFilter<UpdateChannelRequest>>]
    [ProducesResponseType<ChannelResponse>(StatusCodes.Status200OK)]
    public async Task<IActionResult> UpdateAsync(Guid id, UpdateChannelRequest request, CancellationToken cancellationToken) =>
        Respond(await channels.UpdateAsync(MemberId, id, request, cancellationToken));

    /// <summary>Deletes a channel. Its messages are kept until purged. Requires manage_channels.</summary>
    [HttpDelete("{id:guid}")]
    public async Task<IActionResult> DeleteAsync(Guid id, CancellationToken cancellationToken) =>
        RespondNoContent(await channels.DeleteAsync(MemberId, id, cancellationToken));

    /// <summary>Replaces a role's override in this channel; null values inherit the role's guild-wide permissions.</summary>
    [HttpPut("{id:guid}/overrides/{roleId:guid}")]
    [ProducesResponseType<IReadOnlyList<ChannelOverrideResponse>>(StatusCodes.Status200OK)]
    public async Task<IActionResult> SetOverrideAsync(Guid id, Guid roleId, ChannelOverrideRequest request, CancellationToken cancellationToken) =>
        Respond(await channels.SetOverrideAsync(MemberId, id, roleId, request, cancellationToken));

    /// <summary>Removes a role's override, so it inherits everything in this channel.</summary>
    [HttpDelete("{id:guid}/overrides/{roleId:guid}")]
    [ProducesResponseType<IReadOnlyList<ChannelOverrideResponse>>(StatusCodes.Status200OK)]
    public async Task<IActionResult> ClearOverrideAsync(Guid id, Guid roleId, CancellationToken cancellationToken) =>
        Respond(await channels.ClearOverrideAsync(MemberId, id, roleId, cancellationToken));
}
