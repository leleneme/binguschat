// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Text.Json;
using System.Threading.Channels;
using Binguschat.Guild.Services.Domain;
using Binguschat.Guild.Services.Events;

namespace Binguschat.Guild.Services.Typing;

public sealed record TypingStarted(Guid ChannelId, Guid MemberId);

/// <summary>
/// Tells connected members who can view a channel that someone is typing there. Ephemeral like voice frames;
/// a member's reports for one channel closer together than <see cref="MinInterval"/> are dropped.
/// </summary>
public sealed class TypingBroadcaster(IServiceScopeFactory scopes, EventHub hub, ILogger<TypingBroadcaster> logger) : BackgroundService
{
    public static readonly TimeSpan MinInterval = TimeSpan.FromSeconds(3);
    private const int MaxRemembered = 10_000;

    private readonly TimeProvider time = TimeProvider.System;
    private readonly Channel<TypingStarted> started = Channel.CreateUnbounded<TypingStarted>(new UnboundedChannelOptions { SingleReader = true });
    private readonly Lock gate = new();
    private readonly Dictionary<(Guid ChannelId, Guid MemberId), DateTimeOffset> lastSent = [];

    public void Publish(TypingStarted typing)
    {
        var now = time.GetUtcNow();

        lock (gate)
        {
            if (lastSent.TryGetValue((typing.ChannelId, typing.MemberId), out var last) && now - last < MinInterval)
            {
                return;
            }

            if (lastSent.Count >= MaxRemembered)
            {
                foreach (var key in lastSent.Where(entry => now - entry.Value >= MinInterval).Select(entry => entry.Key).ToList())
                {
                    lastSent.Remove(key);
                }
            }

            lastSent[(typing.ChannelId, typing.MemberId)] = now;
        }

        started.Writer.TryWrite(typing);
    }

    protected override async Task ExecuteAsync(CancellationToken stoppingToken)
    {
        try
        {
            await foreach (var typing in started.Reader.ReadAllAsync(stoppingToken))
            {
                try
                {
                    await SendAsync(typing, stoppingToken);
                }
                catch (Exception error) when (error is not OperationCanceledException)
                {
                    logger.LogWarning("Sending a typing frame failed ({Type})", error.GetType().Name);
                }
            }
        }
        catch (OperationCanceledException) when (stoppingToken.IsCancellationRequested)
        {
        }
    }

    private async Task SendAsync(TypingStarted typing, CancellationToken cancellationToken)
    {
        var connections = hub.Connections.Where(connection => connection.MemberId != typing.MemberId).ToList();

        if (connections.Count == 0)
        {
            return;
        }

        await using var scope = scopes.CreateAsyncScope();
        var access = scope.ServiceProvider.GetRequiredService<ChannelAccess>();
        var viewers = await access.ViewersAsync(connections.Select(connection => connection.MemberId).ToHashSet(), typing.ChannelId, cancellationToken);
        var frame = JsonSerializer.SerializeToUtf8Bytes(EventFrames.Typing.Of(typing), EventDispatcher.Json);

        foreach (var connection in connections.Where(connection => viewers.Contains(connection.MemberId)))
        {
            connection.TryEnqueue(frame);
        }
    }
}
