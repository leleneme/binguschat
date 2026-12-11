// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Data;
using Binguschat.Guild.Database;
using Binguschat.Guild.Database.Models;
using Binguschat.Guild.Http;
using Binguschat.Guild.Models;
using Microsoft.EntityFrameworkCore;

namespace Binguschat.Guild.Services.Events;

/// <summary>
/// The durable event log and the write path around it. Every durable change runs in a transaction that
/// first locks the single event-head row, so writes are serialized and events get gap-free,
/// commit-ordered sequence numbers (guild spec §9). Because writers run one at a time, every check made
/// after taking the lock sees all earlier commits, including permission revocations.
/// </summary>
public sealed class EventLog(GuildDbContext db, EventSignal signal)
{
    public static readonly ApiFailure Busy = new(503, "service_busy", "Concurrent update; try again shortly");

    public async Task<Outcome<T>> RunAsync<T>(Func<DateTimeOffset, Task<Outcome<T>>> action, CancellationToken cancellationToken)
    {
        try
        {
            await using var transaction = await db.Database.BeginTransactionAsync(IsolationLevel.ReadCommitted, cancellationToken);

            await db.EventHeads.Where(head => head.Id == 1).ExecuteUpdateAsync(
                setters => setters.SetProperty(head => head.LastSequence, head => head.LastSequence), cancellationToken);

            var result = await action(DateTimeOffset.UtcNow);

            // Failures roll back everything, including consumed challenges, invites and appended events.
            if (result.Failure is null)
            {
                await db.SaveChangesAsync(cancellationToken);
                await transaction.CommitAsync(cancellationToken);
                signal.Notify();
            }

            return result;
        }
        catch (Exception error) when (DatabaseFailures.IsConcurrency(error))
        {
            return Outcome<T>.Fail(Busy);
        }
    }

    /// <summary>Appends an event inside <see cref="RunAsync"/>; it is saved and committed with the change it describes.</summary>
    public async Task<long> AppendAsync(
        string type,
        DateTimeOffset now,
        CancellationToken cancellationToken,
        Guid? channelId = null,
        Guid? memberId = null,
        Guid? resourceId = null,
        int? revision = null)
    {
        await db.EventHeads.Where(head => head.Id == 1).ExecuteUpdateAsync(
            setters => setters.SetProperty(head => head.LastSequence, head => head.LastSequence + 1), cancellationToken);

        long sequence = await db.EventHeads.Where(head => head.Id == 1).Select(head => head.LastSequence).SingleAsync(cancellationToken);

        db.GuildEvents.Add(new GuildEvent
        {
            Sequence = sequence,
            Type = type,
            ChannelId = channelId,
            MemberId = memberId,
            ResourceId = resourceId,
            Revision = revision,
            CreatedAt = now
        });

        return sequence;
    }
}
