// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Guild.Services.Domain;
using Microsoft.AspNetCore.Mvc;

namespace Binguschat.Guild.Controllers;

[Route("api/v1/channels/{channelId:guid}/typing")]
public sealed class TypingController(MessageService messages) : MemberControllerBase
{
    /// <summary>
    /// Says you are typing in the channel, for about 10 seconds; send it again while you keep typing. Requires
    /// view_channel and send_messages.
    /// </summary>
    [HttpPost]
    public async Task<IActionResult> StartAsync(Guid channelId, CancellationToken cancellationToken) =>
        RespondNoContent(await messages.TypingAsync(MemberId, channelId, cancellationToken));
}
