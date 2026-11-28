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

[Route("api/v1/voice")]
public sealed class VoiceStatesController(VoiceService voice) : MemberControllerBase
{
    /// <summary>Who is in the voice channels you can view, with their mute, deafen, camera and screen state.</summary>
    [HttpGet]
    [ProducesResponseType<IReadOnlyList<VoiceStateResponse>>(StatusCodes.Status200OK)]
    public async Task<IActionResult> ListAsync(CancellationToken cancellationToken) =>
        Respond(await voice.ListAsync(MemberId, cancellationToken));

    /// <summary>Reports your own mute and deafen for the voice channel you are in; 409 <c>not_in_voice</c> otherwise.</summary>
    [HttpPut("self")]
    [ServiceFilter<ValidationFilter<VoiceSelfRequest>>]
    [ProducesResponseType<VoiceStateResponse>(StatusCodes.Status200OK)]
    public IActionResult SetSelf(VoiceSelfRequest request) =>
        Respond(voice.SetSelf(MemberId, request.SelfMute!.Value, request.SelfDeaf!.Value));
}
