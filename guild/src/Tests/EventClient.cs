// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Net.WebSockets;
using System.Text;
using System.Text.Json;
using Microsoft.AspNetCore.TestHost;
using Xunit;

namespace Binguschat.Guild.Tests;

/// <summary>A test client for the event socket that reads JSON frames and the close status.</summary>
public sealed class EventClient : IAsyncDisposable
{
    private readonly WebSocket socket;

    private EventClient(WebSocket socket, JsonElement ready)
    {
        this.socket = socket;
        Ready = ready;
    }

    public JsonElement Ready { get; }

    public static async Task<EventClient> ConnectAsync(TestApplication app, string token, string? after = null)
    {
        var client = app.Application.GetTestServer().CreateWebSocketClient();
        client.ConfigureRequest = request => request.Headers.Authorization = $"Bearer {token}";

        var url = after is null ? "wss://guild.test/api/v1/events" : $"wss://guild.test/api/v1/events?after={after}";
        var socket = await client.ConnectAsync(new Uri(url), CancellationToken.None);
        var connection = new EventClient(socket, default);
        var ready = await connection.ReceiveAsync(TimeSpan.FromSeconds(5)) ?? throw new InvalidOperationException("No ready frame");

        Assert.Equal("ready", ready.GetProperty("op").GetString());
        return new EventClient(socket, ready);
    }

    /// <summary>Waits for the next event of <paramref name="type"/> matching <paramref name="match"/>, skipping others.</summary>
    public async Task<JsonElement> WaitForAsync(string type, Func<JsonElement, bool>? match = null, double seconds = 5)
    {
        var deadline = DateTimeOffset.UtcNow.AddSeconds(seconds);

        while (DateTimeOffset.UtcNow < deadline)
        {
            var frame = await ReceiveAsync(deadline - DateTimeOffset.UtcNow);

            if (frame is { } item && item.GetProperty("type").GetString() == type && (match is null || match(item)))
            {
                return item;
            }
        }

        throw new TimeoutException($"No {type} event arrived");
    }

    /// <summary>Collects every event that arrives within <paramref name="seconds"/>.</summary>
    public async Task<List<JsonElement>> DrainAsync(double seconds = 1.5)
    {
        var frames = new List<JsonElement>();
        var deadline = DateTimeOffset.UtcNow.AddSeconds(seconds);

        while (DateTimeOffset.UtcNow < deadline && await ReceiveAsync(deadline - DateTimeOffset.UtcNow) is { } frame)
        {
            frames.Add(frame);
        }

        return frames;
    }

    /// <summary>Reads until the server closes the socket and returns its close code.</summary>
    public async Task<int> ClosedAsync(double seconds = 5)
    {
        var deadline = DateTimeOffset.UtcNow.AddSeconds(seconds);

        while (DateTimeOffset.UtcNow < deadline)
        {
            try
            {
                await ReceiveAsync(deadline - DateTimeOffset.UtcNow);
            }
            catch (Exception error) when (error is WebSocketException or OperationCanceledException)
            {
            }

            if (socket.CloseStatus is { } status)
            {
                return (int)status;
            }
        }

        throw new TimeoutException("The socket did not close");
    }

    private async Task<JsonElement?> ReceiveAsync(TimeSpan timeout)
    {
        if (timeout <= TimeSpan.Zero || socket.State != WebSocketState.Open)
        {
            return null;
        }

        using var cancel = new CancellationTokenSource(timeout);
        var buffer = new byte[64 * 1024];
        using var message = new MemoryStream();

        try
        {
            WebSocketReceiveResult result;

            do
            {
                result = await socket.ReceiveAsync(buffer, cancel.Token);

                if (result.MessageType == WebSocketMessageType.Close)
                {
                    return null;
                }

                message.Write(buffer, 0, result.Count);
            }
            while (!result.EndOfMessage);
        }
        catch (OperationCanceledException)
        {
            return null;
        }

        return JsonDocument.Parse(Encoding.UTF8.GetString(message.ToArray())).RootElement.Clone();
    }

    public async ValueTask DisposeAsync()
    {
        if (socket.State == WebSocketState.Open)
        {
            using var timeout = new CancellationTokenSource(TimeSpan.FromSeconds(2));

            try
            {
                await socket.CloseAsync(WebSocketCloseStatus.NormalClosure, "done", timeout.Token);
            }
            catch (Exception error) when (error is WebSocketException or OperationCanceledException)
            {
            }
        }

        socket.Dispose();
    }
}
