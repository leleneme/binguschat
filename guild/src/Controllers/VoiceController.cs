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

[Route("api/v1/channels/{id:guid}/voice")]
public sealed class VoiceController(VoiceService voice) : MemberControllerBase
{
    /// <summary>The LiveKit URL and a 10-minute token to join a voice channel. Requires view_channel and connect.</summary>
    [HttpPost]
    [ProducesResponseType<VoiceJoinResponse>(StatusCodes.Status200OK)]
    public async Task<IActionResult> JoinAsync(Guid id, CancellationToken cancellationToken) =>
        Respond(await voice.JoinAsync(MemberId, id, cancellationToken));

    /// <summary>Server-mutes or unmutes a member in the voice channel. Requires moderate_voice and a higher rank.</summary>
    [HttpPut("members/{memberId:guid}")]
    [ServiceFilter<ValidationFilter<VoiceMemberRequest>>]
    [ProducesResponseType<VoiceStateResponse>(StatusCodes.Status200OK)]
    public async Task<IActionResult> SetServerMuteAsync(Guid id, Guid memberId, VoiceMemberRequest request, CancellationToken cancellationToken) =>
        Respond(await voice.SetServerMuteAsync(MemberId, id, memberId, request.ServerMute!.Value, cancellationToken));

    /// <summary>Disconnects a member from the voice channel. Requires moderate_voice and a higher rank.</summary>
    [HttpDelete("members/{memberId:guid}")]
    public async Task<IActionResult> DisconnectAsync(Guid id, Guid memberId, CancellationToken cancellationToken) =>
        RespondNoContent(await voice.DisconnectAsync(MemberId, id, memberId, cancellationToken));
}
