// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Guild.Database;
using Microsoft.EntityFrameworkCore;

namespace Binguschat.Guild.Services.Attachments;

/// <summary>
/// Expires uploads that were never attached and removes the files of deleted attachments. Rows are marked
/// deleted first (in the same transaction as the message deletion), so files are removed here, after commit,
/// and a crash only delays removal.
/// </summary>
public sealed class AttachmentCleanupWorker(
    IServiceScopeFactory scopes, AttachmentStorage storage, ILogger<AttachmentCleanupWorker> logger) : BackgroundService
{
    public const int BatchSize = 500;
    private static readonly TimeSpan Interval = TimeSpan.FromMinutes(1);

    protected override async Task ExecuteAsync(CancellationToken stoppingToken)
    {
        while (!stoppingToken.IsCancellationRequested)
        {
            try
            {
                await RunOnceAsync(stoppingToken);
                await Task.Delay(Interval, stoppingToken);
            }
            catch (OperationCanceledException) when (stoppingToken.IsCancellationRequested)
            {
                return;
            }
            catch (Exception error)
            {
                logger.LogWarning("Attachment cleanup failed ({Type}); will retry", error.GetType().Name);
                await Task.Delay(Interval, stoppingToken);
            }
        }
    }

    public async Task RunOnceAsync(CancellationToken cancellationToken)
    {
        await using var scope = scopes.CreateAsyncScope();
        var db = scope.ServiceProvider.GetRequiredService<GuildDbContext>();
        var now = DateTimeOffset.UtcNow;
        var expiredBefore = now - AttachmentService.PendingLifetime;

        await db.Attachments.Where(item => item.MessageId == null && item.DeletedAt == null && item.CreatedAt <= expiredBefore)
            .ExecuteUpdateAsync(setters => setters.SetProperty(item => item.DeletedAt, now), cancellationToken);

        var deleted = await db.Attachments.Where(item => item.DeletedAt != null)
            .OrderBy(item => item.DeletedAt).Select(item => item.Id).Take(BatchSize)
            .ToListAsync(cancellationToken);

        foreach (var id in deleted)
        {
            storage.Delete(id);
        }

        await db.Attachments.Where(item => deleted.Contains(item.Id)).ExecuteDeleteAsync(cancellationToken);
        storage.DiscardStaleIncoming(AttachmentService.PendingLifetime);
    }
}
