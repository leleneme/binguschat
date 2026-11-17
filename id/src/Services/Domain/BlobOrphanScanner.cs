// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Id.Configuration;
using Binguschat.Id.Database;
using Binguschat.Id.Database.Models;
using Binguschat.Id.Services.Core;
using Microsoft.EntityFrameworkCore;

namespace Binguschat.Id.Services.Domain;

public sealed class BlobOrphanScanner(
    AppConfig config, IBlobStorage blobs, IServiceScopeFactory scopes, ILogger<BlobOrphanScanner> logger) : BackgroundService
{
    private readonly Guid leaseId = Guid.NewGuid();
    private IEnumerator<string>? files;
    private int shard = -1;

    protected override async Task ExecuteAsync(CancellationToken stoppingToken)
    {
        if (!config.BlobScan.Enabled || blobs is not FileSystemBlobStorage filesystem)
        {
            return;
        }

        try
        {
            do
            {
                try
                {
                    await ScanAsync(filesystem, stoppingToken);
                }
                catch (OperationCanceledException) when (stoppingToken.IsCancellationRequested)
                {
                    throw;
                }
                catch (Exception error)
                {
                    files?.Dispose();
                    files = null;
                    shard = -1;
                    logger.LogWarning("Blob orphan scan failed ({Type}); will retry from checkpoint", error.GetType().Name);
                }

                await Task.Delay(TimeSpan.FromSeconds(config.BlobScan.IntervalSeconds), stoppingToken);
            }
            while (!stoppingToken.IsCancellationRequested);
        }
        catch (OperationCanceledException) when (stoppingToken.IsCancellationRequested)
        {
            // The current shard is replayed after a restart; inspection is idempotent.
        }
        finally
        {
            files?.Dispose();
        }
    }

    private async Task ScanAsync(FileSystemBlobStorage filesystem, CancellationToken cancellationToken)
    {
        await using var scope = scopes.CreateAsyncScope();
        var db = scope.ServiceProvider.GetRequiredService<IdDbContext>();

        var progress = await db.BlobScanProgress.SingleOrDefaultAsync(item => item.Id == "avatars", cancellationToken);
        if (progress is null)
        {
            db.BlobScanProgress.Add(new BlobScanProgress());
            await db.SaveChangesAsync(cancellationToken);
            return;
        }

        var now = DateTimeOffset.UtcNow;
        int claimed = await db.BlobScanProgress.Where(item => item.Id == progress.Id &&
            (item.LeaseId == leaseId || item.LeaseExpiresAt == null || item.LeaseExpiresAt <= now))
            .ExecuteUpdateAsync(setters => setters
                .SetProperty(item => item.LeaseId, leaseId)
                .SetProperty(item => item.LeaseExpiresAt, now.AddSeconds(config.BlobScan.IntervalSeconds + 120)), cancellationToken);

        if (claimed == 0)
        {
            return;
        }

        progress = await db.BlobScanProgress.SingleAsync(item => item.Id == progress.Id, cancellationToken);
        if (shard != progress.Shard)
        {
            files?.Dispose();
            files = null;
            shard = progress.Shard;
        }

        for (int inspected = 0; inspected < config.BlobScan.BatchSize; inspected++)
        {
            cancellationToken.ThrowIfCancellationRequested();

            files ??= filesystem.EnumerateAvatarShard(shard);
            bool more;
            try
            {
                more = files.MoveNext();
            }
            catch (DirectoryNotFoundException)
            {
                more = false;
            }

            if (!more)
            {
                files.Dispose();
                files = null;
                shard = (shard + 1) % 65536;
                continue;
            }

            var candidate = filesystem.DescribeAvatarFile(shard, files.Current);
            if (candidate is null)
            {
                continue;
            }

            try
            {
                await InspectAsync(filesystem, candidate, cancellationToken);
            }
            catch (OperationCanceledException) when (cancellationToken.IsCancellationRequested)
            {
                throw;
            }
            catch (Exception error)
            {
                logger.LogWarning("Blob orphan inspection failed ({Type}); later scans will retry", error.GetType().Name);
            }
        }

        int advanced = await db.BlobScanProgress.Where(item => item.Id == progress.Id && item.Version == progress.Version &&
            item.LeaseId == leaseId && item.LeaseExpiresAt > DateTimeOffset.UtcNow)
            .ExecuteUpdateAsync(setters => setters
                .SetProperty(item => item.Shard, shard)
                .SetProperty(item => item.Version, Guid.NewGuid()), cancellationToken);

        if (advanced == 0)
        {
            // Another instance advanced the shared checkpoint. Reopen at its position next pass.
            files?.Dispose();
            files = null;
            shard = -1;
        }
    }

    private async Task InspectAsync(FileSystemBlobStorage filesystem, AvatarBlobFile candidate, CancellationToken cancellationToken)
    {
        var cutoff = DateTimeOffset.UtcNow.AddHours(-config.BlobScan.GraceHours);
        if (filesystem.GetLastWriteTime("avatars", candidate.Id) is not { } written || written > cutoff)
        {
            return;
        }

        await using var scope = scopes.CreateAsyncScope();
        var db = scope.ServiceProvider.GetRequiredService<IdDbContext>();
        var maintenance = scope.ServiceProvider.GetRequiredService<BlobMaintenance>();
        await using var transaction = await db.Database.BeginTransactionAsync(cancellationToken);

        var reference = $"fs:avatars:{candidate.TargetId}";
        await maintenance.LockAsync(reference, cancellationToken);

        // Recheck after the publication lock: an upload may have replaced the scanned file.
        if (filesystem.GetLastWriteTime("avatars", candidate.Id) is not { } current || current > cutoff)
        {
            return;
        }

        if (candidate.Temporary)
        {
            await filesystem.DeleteAsync("avatars", candidate.Id, cancellationToken);
        }
        else if (!await db.Users.AnyAsync(user => user.AvatarBlob == reference, cancellationToken))
        {
            // Preserve any later deadline set by normal reference removal.
            await db.BlobCleanup.Where(item => item.Reference == reference && item.DueAt == null)
                .ExecuteUpdateAsync(setters => setters.SetProperty(item => item.DueAt, DateTimeOffset.UtcNow), cancellationToken);
        }

        await transaction.CommitAsync(cancellationToken);
    }
}
