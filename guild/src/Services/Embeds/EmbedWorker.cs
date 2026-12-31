// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Text.Json;
using System.Threading.Channels;
using Binguschat.Guild.Configuration;
using Binguschat.Guild.Database;
using Binguschat.Guild.Database.Models;
using Binguschat.Guild.Http;
using Binguschat.Guild.Models;
using Binguschat.Guild.Models.Responses;
using Binguschat.Guild.Services.Core;
using Binguschat.Guild.Services.Events;
using Microsoft.EntityFrameworkCore;
using Channel = System.Threading.Channels.Channel;

namespace Binguschat.Guild.Services.Embeds;

/// <summary>
/// Adds the previews of a message's links after it was sent, so nothing about them can delay or fail the
/// message. The queue is not kept: messages waiting when the guild stops stay without previews.
/// </summary>
public sealed class EmbedWorker(
    IServiceScopeFactory scopes, EmbedCache cache, AppConfig config, ILogger<EmbedWorker> logger) : BackgroundService
{
    private const int Workers = 8;
    private const int MaxQueued = 1000;
    private const int MaxAttempts = 3;

    private readonly Channel<Job> queue = Channel.CreateBounded<Job>(
        new BoundedChannelOptions(MaxQueued) { FullMode = BoundedChannelFullMode.DropWrite });

    /// <summary>Asks for the previews of a message that was saved. Returns at once.</summary>
    public void Enqueue(MessageResponse message)
    {
        if (config.Embeds.Enabled && EmbedLinks.In(message.Content) is { Count: > 0 } links)
        {
            queue.Writer.TryWrite(new Job(message.Id, message.AuthorMemberId, message.Revision, links));
        }
    }

    public static IReadOnlyList<EmbedResponse> Read(string? embeds) =>
        embeds is null ? [] : JsonSerializer.Deserialize<IReadOnlyList<EmbedResponse>>(embeds, StrictJson.Extensible) ?? [];

    /// <summary>The embeds as a message stores them; null for none.</summary>
    public static string? Write(IReadOnlyList<EmbedResponse> embeds) =>
        embeds.Count == 0 ? null : JsonSerializer.Serialize(embeds, StrictJson.Extensible);

    /// <summary>The embeds whose links the text still has.</summary>
    public static string? Keep(string? embeds, string? content)
    {
        var links = EmbedLinks.In(content).Select(link => link.Url).ToHashSet(StringComparer.Ordinal);
        return Write(Read(embeds).Where(embed => links.Contains(embed.Url)).ToList());
    }

    protected override Task ExecuteAsync(CancellationToken stoppingToken) =>
        Task.WhenAll(Enumerable.Range(0, Workers).Select(_ => WorkAsync(stoppingToken)));

    private async Task WorkAsync(CancellationToken stoppingToken)
    {
        try
        {
            await foreach (var job in queue.Reader.ReadAllAsync(stoppingToken))
            {
                try
                {
                    await RunAsync(job, stoppingToken);
                }
                catch (Exception error) when (!stoppingToken.IsCancellationRequested)
                {
                    logger.LogWarning("Adding link previews failed ({Type})", error.GetType().Name);
                }
            }
        }
        catch (OperationCanceledException) when (stoppingToken.IsCancellationRequested)
        {
        }
    }

    private async Task RunAsync(Job job, CancellationToken cancellationToken)
    {
        var found = await Task.WhenAll(job.Links.Select(link => cache.FindAsync(link, job.AuthorId, cancellationToken)));

        if (found.All(embed => embed is null))
        {
            return;
        }

        for (int attempt = 1; attempt <= MaxAttempts; attempt++)
        {
            if ((await AttachAsync(job, found, cancellationToken)).Failure is null)
            {
                return;
            }

            await Task.Delay(TimeSpan.FromMilliseconds(200 * attempt), cancellationToken);
        }
    }

    private async Task<Outcome<bool>> AttachAsync(Job job, IReadOnlyList<EmbedResponse?> found, CancellationToken cancellationToken)
    {
        await using var scope = scopes.CreateAsyncScope();
        var db = scope.ServiceProvider.GetRequiredService<GuildDbContext>();
        var events = scope.ServiceProvider.GetRequiredService<EventLog>();

        return await events.RunAsync<bool>(async now =>
        {
            var message = await db.Messages.AsNoTracking().SingleOrDefaultAsync(item => item.Id == job.MessageId, cancellationToken);

            // An edit asks for its own previews.
            if (message is null || message.DeletedAt is not null || message.Revision != job.Revision)
            {
                return Outcome<bool>.Success(false);
            }

            var had = Read(message.Embeds);

            var embeds = job.Links.Select((link, index) => found[index] ?? had.FirstOrDefault(embed => embed.Url == link.Url))
                .OfType<EmbedResponse>().ToList();

            if (embeds.SequenceEqual(had))
            {
                return Outcome<bool>.Success(false);
            }

            await db.Messages.Where(item => item.Id == message.Id)
                .ExecuteUpdateAsync(setters => setters.SetProperty(item => item.Embeds, Write(embeds)), cancellationToken);

            await events.AppendAsync(EventTypes.MessageEmbedsUpdated, now, cancellationToken,
                channelId: message.ChannelId, memberId: message.AuthorMemberId, resourceId: message.Id, revision: message.Revision);

            return Outcome<bool>.Success(true);
        }, cancellationToken);
    }

    private sealed record Job(Guid MessageId, Guid AuthorId, int Revision, IReadOnlyList<EmbedLink> Links);
}
