// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Text.Json;
using System.Threading.Channels;
using Binguschat.Guild.Services.Domain;
using Binguschat.Guild.Services.Events;

namespace Binguschat.Guild.Services.Voice;

/// <summary>A voice frame and the channel whose viewers receive it.</summary>
public sealed record VoiceChange(EventFrames.Voice Frame, Guid ChannelId);

/// <summary>
/// Sends voice frames to connected members who can view the channel, in the order the changes happened.
/// Frames are ephemeral: not logged, and lost for sockets that are not connected.
/// </summary>
public sealed class VoiceBroadcaster(IServiceScopeFactory scopes, EventHub hub, ILogger<VoiceBroadcaster> logger) : BackgroundService
{
    private readonly Channel<VoiceChange> changes = Channel.CreateUnbounded<VoiceChange>(new UnboundedChannelOptions { SingleReader = true });

    public void Publish(VoiceChange change) => changes.Writer.TryWrite(change);

    protected override async Task ExecuteAsync(CancellationToken stoppingToken)
    {
        try
        {
            await foreach (var change in changes.Reader.ReadAllAsync(stoppingToken))
            {
                try
                {
                    await SendAsync(change, stoppingToken);
                }
                catch (Exception error) when (error is not OperationCanceledException)
                {
                    logger.LogWarning("Sending a voice update failed ({Type}); clients correct it when they next load voice states", error.GetType().Name);
                }
            }
        }
        catch (OperationCanceledException) when (stoppingToken.IsCancellationRequested)
        {
        }
    }

    private async Task SendAsync(VoiceChange change, CancellationToken cancellationToken)
    {
        var connections = hub.Connections;

        if (connections.Count == 0)
        {
            return;
        }

        await using var scope = scopes.CreateAsyncScope();
        var access = scope.ServiceProvider.GetRequiredService<ChannelAccess>();
        var viewers = await access.ViewersAsync(connections.Select(connection => connection.MemberId).ToHashSet(), change.ChannelId, cancellationToken);
        var frame = JsonSerializer.SerializeToUtf8Bytes(change.Frame, EventDispatcher.Json);

        foreach (var connection in connections.Where(connection => viewers.Contains(connection.MemberId)))
        {
            connection.TryEnqueue(frame);
        }
    }
}
