// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Security.Claims;
using System.Text.Json;
using Binguschat.Guild.Http;
using Binguschat.Guild.Http.Authentication;
using Binguschat.Guild.Services.Events;
using Microsoft.AspNetCore.Mvc;

namespace Binguschat.Guild.Controllers;

[Route("api/v1/events")]
public sealed class EventsController(EventHub hub, EventDispatcher dispatcher, IHostApplicationLifetime lifetime) : MemberControllerBase
{
    private static readonly ApiFailure WebSocketRequired = new(400, "websocket_required", "This endpoint only accepts WebSocket upgrades");
    private static readonly ApiFailure Full = new(503, "service_busy", "Too many open event connections; try again shortly");

    /// <summary>
    /// The event socket. Authenticate with the bearer header in the upgrade request. The first frame is
    /// <c>ready</c> with the cursor live events follow from; then <c>event</c> frames. One socket per session:
    /// connecting again replaces the previous socket.
    /// </summary>
    [HttpGet]
    public async Task<IActionResult> ConnectAsync()
    {
        if (!HttpContext.WebSockets.IsWebSocketRequest)
        {
            return ApiResults.Failure(HttpContext, WebSocketRequired);
        }

        if (!hub.HasCapacity)
        {
            return ApiResults.Failure(HttpContext, Full);
        }

        var sessionId = Guid.Parse(User.FindFirstValue(GuildSessionHandler.SessionIdClaim)!);

        // Pings detect dead peers; a missing pong within the timeout closes the socket.
        using var socket = await HttpContext.WebSockets.AcceptWebSocketAsync(new WebSocketAcceptContext
        {
            KeepAliveInterval = TimeSpan.FromSeconds(20),
            KeepAliveTimeout = TimeSpan.FromSeconds(20)
        });

        var connection = new EventConnection(socket, MemberId, sessionId);

        // Taking the delivery lock makes the ready cursor exact: every later event reaches this socket.
        await hub.Delivery.WaitAsync(HttpContext.RequestAborted);

        try
        {
            var ready = new EventFrames.Ready(EventFrames.Version, "ready", dispatcher.Cursor.ToString(System.Globalization.CultureInfo.InvariantCulture),
                MemberId, sessionId);

            connection.TryEnqueue(JsonSerializer.SerializeToUtf8Bytes(ready, EventDispatcher.Json));
            hub.Register(connection);
        }
        finally
        {
            hub.Delivery.Release();
        }

        try
        {
            using var stopping = CancellationTokenSource.CreateLinkedTokenSource(HttpContext.RequestAborted, lifetime.ApplicationStopping);
            await connection.RunAsync(stopping.Token);
        }
        finally
        {
            hub.Remove(connection);
        }

        return new EmptyResult();
    }
}
