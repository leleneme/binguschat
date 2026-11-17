// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Id.Database;
using Binguschat.Id.Database.Models;
using Binguschat.Id.Services.Core;
using Microsoft.EntityFrameworkCore;

namespace Binguschat.Id.Services.Domain;

public sealed class BlobMaintenance(IdDbContext db, IBlobStorage blobs)
{
    // Call inside the feature transaction. Writers and cleanup take this same row lock.
    public async Task LockAsync(string reference, CancellationToken cancellationToken)
    {
        int locked = await db.BlobCleanup.Where(item => item.Reference == reference).ExecuteUpdateAsync(
            setters => setters.SetProperty(item => item.Version, Guid.NewGuid()), cancellationToken);

        if (locked == 0)
        {
            db.BlobCleanup.Add(new BlobCleanup { Reference = reference });
            await db.SaveChangesAsync(cancellationToken);
        }
    }

    public async Task ScheduleAsync(string? reference, CancellationToken cancellationToken)
    {
        if (reference is null)
        {
            return;
        }

        await LockAsync(reference, cancellationToken);

        await db.BlobCleanup.Where(item => item.Reference == reference).ExecuteUpdateAsync(
            setters => setters.SetProperty(item => item.DueAt, DateTimeOffset.UtcNow.AddHours(24)), cancellationToken);
    }

    public async Task SweepAsync(CancellationToken cancellationToken)
    {
        var now = DateTimeOffset.UtcNow;
        var pending = await db.BlobCleanup.Where(item => item.DueAt <= now)
            .OrderBy(item => item.DueAt).Select(item => item.Reference).Take(50).ToListAsync(cancellationToken);

        foreach (var reference in pending)
        {
            await using var transaction = await db.Database.BeginTransactionAsync(cancellationToken);

            int locked = await db.BlobCleanup.Where(item => item.Reference == reference && item.DueAt <= now)
                .ExecuteUpdateAsync(setters => setters.SetProperty(item => item.Version, Guid.NewGuid()), cancellationToken);

            if (locked == 0)
            {
                continue;
            }

            bool referenced = await db.Users.AnyAsync(user => user.AvatarBlob == reference, cancellationToken);
            if (!referenced)
            {
                var parts = reference.Split(':', 3);
                if (parts is not ["fs", var pool, var id])
                {
                    throw new InvalidOperationException("Unsupported blob provider in cleanup");
                }

                await blobs.DeleteAsync(pool, id, cancellationToken);
            }

            // Keep the lock row so a concurrent publisher cannot race file deletion.
            await db.BlobCleanup.Where(item => item.Reference == reference).ExecuteUpdateAsync(
                setters => setters.SetProperty(item => item.DueAt, (DateTimeOffset?)null), cancellationToken);
            await transaction.CommitAsync(cancellationToken);
        }
    }
}
