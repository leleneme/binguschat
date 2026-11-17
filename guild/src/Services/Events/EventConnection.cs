// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Net.WebSockets;
using System.Threading.Channels;

namespace Binguschat.Guild.Services.Events;

/// <summary>Close codes sent to event clients, in the 4000 range reserved for applications.</summary>
public static class EventCloseCodes
{
    public const int InvalidSession = 4001;
    public const int Removed = 4003;
    public const int Replaced = 4004;
    public const int SlowConsumer = 4008;
    public const int RevalidationRequired = 4009;
}

/// <summary>
/// One event socket. Frames are queued without blocking the dispatcher and written in order by a single
/// writer; a client that falls more than <see cref="MaxQueuedFrames"/> frames or <see cref="MaxQueuedBytes"/>
/// behind is disconnected and should reconnect.
/// </summary>
public sealed class EventConnection(WebSocket socket, Guid memberId, Guid sessionId)
{
    public const int MaxQueuedFrames = 256;
    public const int MaxQueuedBytes = 1024 * 1024;
    public const int MaxInboundBytes = 64 * 1024;
    private static readonly TimeSpan SendTimeout = TimeSpan.FromSeconds(15);

    private readonly Channel<byte[]> outbound = Channel.CreateBounded<byte[]>(
        new BoundedChannelOptions(MaxQueuedFrames) { SingleReader = true, FullMode = BoundedChannelFullMode.Wait });

    private readonly CancellationTokenSource stopping = new();
    private long queuedBytes;
    private int closing;

    public Guid MemberId { get; } = memberId;

    /// <summary>Events up to this sequence were already sent (by replay) or covered (by a snapshot).</summary>
    public long After { get; init; }
    public Guid SessionId { get; } = sessionId;

    /// <summary>Queues a frame. Returns false, and starts closing the socket, if the client is too far behind.</summary>
    public bool TryEnqueue(byte[] frame)
    {
        if (Interlocked.Add(ref queuedBytes, frame.Length) > MaxQueuedBytes || !outbound.Writer.TryWrite(frame))
        {
            Close(EventCloseCodes.SlowConsumer, "slow_consumer");
            return false;
        }

        return true;
    }

    /// <summary>Asks the connection to close; queued frames are discarded. Safe to call more than once.</summary>
    public void Close(int code, string reason)
    {
        if (Interlocked.Exchange(ref closing, 1) == 1)
        {
            return;
        }

        outbound.Writer.TryComplete();
        _ = CloseSocketAsync(code, reason);
    }

    /// <summary>Runs until the socket closes: one task writes queued frames, the other reads (and discards) client frames.</summary>
    public async Task RunAsync(CancellationToken cancellationToken)
    {
        using var linked = CancellationTokenSource.CreateLinkedTokenSource(cancellationToken, stopping.Token);

        var writer = WriteAsync(linked.Token);
        var reader = ReadAsync(linked.Token);

        await Task.WhenAny(writer, reader);
        await stopping.CancelAsync();

        try
        {
            await Task.WhenAll(writer, reader);
        }
        catch (Exception error) when (error is OperationCanceledException or WebSocketException)
        {
            // The socket is gone either way.
        }
    }

    private async Task WriteAsync(CancellationToken cancellationToken)
    {
        await foreach (var frame in outbound.Reader.ReadAllAsync(cancellationToken))
        {
            Interlocked.Add(ref queuedBytes, -frame.Length);

            using var timeout = CancellationTokenSource.CreateLinkedTokenSource(cancellationToken);
            timeout.CancelAfter(SendTimeout);
            await socket.SendAsync(frame, WebSocketMessageType.Text, true, timeout.Token);
        }
    }

    // Clients have nothing to send yet; reading still processes pings and close frames and bounds input.
    private async Task ReadAsync(CancellationToken cancellationToken)
    {
        var buffer = new byte[8192];
        long received = 0;

        while (socket.State == WebSocketState.Open)
        {
            var result = await socket.ReceiveAsync(buffer, cancellationToken);

            if (result.MessageType == WebSocketMessageType.Close)
            {
                Close((int)WebSocketCloseStatus.NormalClosure, "closed");
                return;
            }

            received = result.EndOfMessage ? 0 : received + result.Count;

            if (received > MaxInboundBytes)
            {
                Close((int)WebSocketCloseStatus.MessageTooBig, "frame_too_large");
                return;
            }
        }
    }

    private async Task CloseSocketAsync(int code, string reason)
    {
        try
        {
            using var timeout = new CancellationTokenSource(TimeSpan.FromSeconds(5));

            if (socket.State is WebSocketState.Open or WebSocketState.CloseReceived)
            {
                await socket.CloseOutputAsync((WebSocketCloseStatus)code, reason, timeout.Token);
            }
        }
        catch (Exception error) when (error is WebSocketException or OperationCanceledException or ObjectDisposedException)
        {
            // Already closed or unreachable.
        }
        finally
        {
            await stopping.CancelAsync();
        }
    }
}
