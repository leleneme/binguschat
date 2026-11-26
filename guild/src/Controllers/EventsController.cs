// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Globalization;
using System.Net.WebSockets;
using System.Security.Claims;
using System.Text.Json;
using Binguschat.Guild.Http;
using Binguschat.Guild.Http.Authentication;
using Binguschat.Guild.Models.Responses;
using Binguschat.Guild.Services.Events;
using Microsoft.AspNetCore.Mvc;

namespace Binguschat.Guild.Controllers;

[Route("api/v1/events")]
public sealed class EventsController(EventHub hub, EventDispatcher dispatcher, EventPolls polls, IHostApplicationLifetime lifetime)
    : MemberControllerBase
{
    private static readonly ApiFailure WebSocketRequired = new(400, "websocket_required", "This endpoint only accepts WebSocket upgrades");
    private static readonly ApiFailure Full = new(503, "service_busy", "Too many open event connections; try again shortly",
        RetryAfter: 5);

    /// <summary>
    /// The event socket. Authenticate with the bearer header in the upgrade request. Pass <c>after</c> (a
    /// cursor) to resume: missed events are replayed, then live ones follow. If too much was missed, the
    /// upgrade is refused with <c>409 resync_required</c>: load a snapshot and reconnect after its cursor.
    /// One socket per session; connecting again replaces the previous socket.
    /// </summary>
    [HttpGet]
    public async Task<IActionResult> ConnectAsync([FromQuery] long? after)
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
        EventConnection connection;
        WebSocket socket;

        // Holding the delivery lock from planning to registration means no event can fall between the
        // replayed ones and live delivery, and none is sent twice.
        await hub.Delivery.WaitAsync(HttpContext.RequestAborted);

        try
        {
            var (plan, failure) = await dispatcher.PlanAsync(MemberId, after, HttpContext.RequestAborted);

            if (failure is not null)
            {
                return ApiResults.Failure(HttpContext, failure);
            }

            // Pings detect dead peers; a missing pong within the timeout closes the socket.
            socket = await HttpContext.WebSockets.AcceptWebSocketAsync(new WebSocketAcceptContext
            {
                KeepAliveInterval = TimeSpan.FromSeconds(20),
                KeepAliveTimeout = TimeSpan.FromSeconds(20)
            });

            connection = new EventConnection(socket, MemberId, sessionId) { After = plan!.Cursor };

            var ready = new EventFrames.Ready(EventFrames.Version, "ready", plan.Cursor.ToString(CultureInfo.InvariantCulture),
                plan.Resumed, MemberId, sessionId);

            bool queued = connection.TryEnqueue(JsonSerializer.SerializeToUtf8Bytes(ready, EventDispatcher.Json)) &&
                plan.Frames.All(connection.TryEnqueue);

            if (queued)
            {
                hub.Register(connection);
            }
        }
        finally
        {
            hub.Delivery.Release();
        }

        using (socket)
        {
            try
            {
                using var stopping = CancellationTokenSource.CreateLinkedTokenSource(HttpContext.RequestAborted, lifetime.ApplicationStopping);
                await connection.RunAsync(stopping.Token);
            }
            finally
            {
                hub.Remove(connection);
            }
        }

        return new EmptyResult();
    }

    /// <summary>
    /// Background polling for guilds the client is not actively in. Returns the events after <c>after</c>
    /// that concern the caller in full, and counts for the rest. With <c>wait</c> (0–30 seconds), an answer
    /// with nothing visible is held until something happens or the wait ends. Without <c>after</c>, answers
    /// at once with the current head as the cursor. One held poll per session; a newer one releases it.
    /// </summary>
    [HttpGet("poll")]
    [ProducesResponseType<PollResponse>(StatusCodes.Status200OK)]
    public async Task<IActionResult> PollAsync([FromQuery] long? after, [FromQuery] int wait = 0)
    {
        if (wait > 0 && !hub.HasCapacity)
        {
            return ApiResults.Failure(HttpContext, Full);
        }

        var sessionId = Guid.Parse(User.FindFirstValue(GuildSessionHandler.SessionIdClaim)!);
        var seconds = Math.Clamp(wait, 0, EventPolls.MaxWaitSeconds);

        // Shutting down releases a held poll with what it has, rather than failing it.
        var result = await polls.PollAsync(sessionId, MemberId, after, TimeSpan.FromSeconds(seconds), lifetime.ApplicationStopping,
            HttpContext.RequestAborted);

        return Respond(result);
    }
}
