// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Guild.Configuration;
using Binguschat.Guild.Database;
using Microsoft.EntityFrameworkCore;

namespace Binguschat.Guild.Services.Events;

/// <summary>
/// Deletes events older than the retention window, in batches. Events the dispatcher has not delivered yet
/// are never deleted, whatever their age.
/// </summary>
public sealed class EventRetentionWorker(
    IServiceScopeFactory scopes, EventDispatcher dispatcher, AppConfig config, ILogger<EventRetentionWorker> logger) : BackgroundService
{
    public const int BatchSize = 5000;
    private static readonly TimeSpan Interval = TimeSpan.FromMinutes(5);

    protected override async Task ExecuteAsync(CancellationToken stoppingToken)
    {
        while (!stoppingToken.IsCancellationRequested)
        {
            try
            {
                await PruneAsync(DateTimeOffset.UtcNow.AddHours(-config.Events.RetentionHours), stoppingToken);
                await Task.Delay(Interval, stoppingToken);
            }
            catch (OperationCanceledException) when (stoppingToken.IsCancellationRequested)
            {
                return;
            }
            catch (Exception error)
            {
                logger.LogWarning("Event retention failed ({Type}); will retry", error.GetType().Name);
                await Task.Delay(Interval, stoppingToken);
            }
        }
    }

    /// <summary>Deletes delivered events created before <paramref name="cutoff"/>.</summary>
    public async Task PruneAsync(DateTimeOffset cutoff, CancellationToken cancellationToken)
    {
        await using var scope = scopes.CreateAsyncScope();
        var db = scope.ServiceProvider.GetRequiredService<GuildDbContext>();
        long delivered = dispatcher.Cursor;

        while (true)
        {
            var oldest = await db.GuildEvents.Where(item => item.CreatedAt < cutoff && item.Sequence <= delivered)
                .OrderBy(item => item.Sequence).Select(item => item.Sequence).Take(BatchSize).ToListAsync(cancellationToken);

            if (oldest.Count == 0)
            {
                return;
            }

            long last = oldest[^1];
            await db.GuildEvents.Where(item => item.Sequence <= last && item.CreatedAt < cutoff)
                .ExecuteDeleteAsync(cancellationToken);

            if (oldest.Count < BatchSize)
            {
                return;
            }
        }
    }
}
