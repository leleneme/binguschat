// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Globalization;
using Binguschat.Guild.Configuration;
using Binguschat.Guild.Database;
using Binguschat.Guild.Database.Models;
using Binguschat.Guild.Http;
using Binguschat.Guild.Models;
using Binguschat.Guild.Models.Responses;
using Binguschat.Guild.Services.Domain;
using Microsoft.EntityFrameworkCore;

namespace Binguschat.Guild.Services.Events;

/// <summary>
/// Background polling (guild spec §6): for guilds a client is not actively in, the events that concern
/// the caller in full, and only counts for everything else. Reads the durable log directly, so it works
/// from any retained cursor; the dispatcher only wakes held polls.
/// </summary>
public sealed class EventPolls(
    GuildDbContext db,
    IServiceProvider services,
    GuildAdministration administration,
    ChannelAccess access,
    EventHub hub,
    AppConfig config)
{
    /// <summary>The most events one answer covers.</summary>
    public const int MaxEvents = 10_000;

    /// <summary>The most relevant events one answer returns in full; the answer ends at the last of them.</summary>
    public const int MaxRelevant = 200;

    public const int MaxWaitSeconds = 30;

    private static readonly string[] MentionTypes = ["message.created", "message.updated"];
    private static readonly string[] SelfTypes = ["member.updated", "member.removed"];

    // Channel events every member receives, even for channels they cannot see (or that no longer exist).
    private static readonly string[] ChannelWideTypes = ["channel.deleted", "channel.permissions_updated"];

    /// <summary>
    /// Answers a poll after <paramref name="after"/> (the current head when null). When nothing visible
    /// happened, waits up to <paramref name="wait"/> for the dispatcher to deliver more, unless the poll is
    /// released by a newer poll of the same session, the session ending, or <paramref name="release"/>.
    /// </summary>
    public async Task<Outcome<PollResponse>> PollAsync(
        Guid sessionId, Guid memberId, long? after, TimeSpan wait, CancellationToken release, CancellationToken cancellationToken)
    {
        // Taken before the first read: a batch delivered while reading still wakes the wait below.
        var delivery = hub.NextDelivery;
        var answer = await AnswerAsync(memberId, after, cancellationToken);

        if (answer.Failure is not null || wait <= TimeSpan.Zero || answer.Value!.More || answer.Value.Activity.Events > 0)
        {
            return answer;
        }

        var held = hub.Hold(sessionId, memberId);

        try
        {
            using var released = CancellationTokenSource.CreateLinkedTokenSource(cancellationToken, held.Woken, release);
            var deadline = DateTimeOffset.UtcNow + wait;

            while (true)
            {
                var remaining = deadline - DateTimeOffset.UtcNow;

                if (remaining <= TimeSpan.Zero)
                {
                    return answer;
                }

                try
                {
                    await delivery.WaitAsync(remaining, released.Token);
                }
                catch (TimeoutException)
                {
                    return answer;
                }
                catch (OperationCanceledException) when (!cancellationToken.IsCancellationRequested)
                {
                    // Released early: answer with whatever is there now, such as the event that ended the membership.
                    return await AnswerAsync(memberId, after, cancellationToken);
                }

                delivery = hub.NextDelivery;
                answer = await AnswerAsync(memberId, after, cancellationToken);

                if (answer.Failure is not null || answer.Value!.More || answer.Value.Activity.Events > 0)
                {
                    return answer;
                }
            }
        }
        finally
        {
            hub.Release(held);
        }
    }

    private async Task<Outcome<PollResponse>> AnswerAsync(Guid memberId, long? after, CancellationToken cancellationToken)
    {
        long head = await db.EventHeads.Select(item => item.LastSequence).SingleAsync(cancellationToken);
        long start = after ?? head;

        if (start < 0 || start > head)
        {
            return Outcome<PollResponse>.Fail(EventDispatcher.InvalidCursor);
        }

        if (start == head)
        {
            return Outcome<PollResponse>.Success(Empty(head, false));
        }

        // Every event after the cursor must still be retained, or the client would miss some silently.
        long? oldest = await db.GuildEvents.MinAsync(item => (long?)item.Sequence, cancellationToken);

        if (oldest is null || oldest > start + 1)
        {
            return Outcome<PollResponse>.Fail(EventDispatcher.ResyncRequired);
        }

        long end = Math.Min(head, start + MaxEvents);
        var channels = await VisibleChannelsAsync(memberId, cancellationToken);

        // Built from current state: a mention removed by an edit or a delete no longer concerns the caller.
        var relevant = await db.GuildEvents
            .Where(item => item.Sequence > start && item.Sequence <= end)
            .Where(item =>
                (MentionTypes.Contains(item.Type) && item.ChannelId != null && channels.Contains(item.ChannelId.Value) &&
                    db.MessageMentions.Any(mention => mention.MessageId == item.ResourceId && mention.MemberId == memberId)) ||
                (SelfTypes.Contains(item.Type) && item.MemberId == memberId))
            .OrderBy(item => item.Sequence)
            .Take(MaxRelevant + 1)
            .ToListAsync(cancellationToken);

        // Too many to return at once: end this answer at the last one returned, and let the client poll again.
        if (relevant.Count > MaxRelevant)
        {
            relevant.RemoveAt(MaxRelevant);
            end = relevant[^1].Sequence;
        }

        var range = db.GuildEvents
            .Where(item => item.Sequence > start && item.Sequence <= end)
            .Where(item => item.ChannelId == null || channels.Contains(item.ChannelId.Value) || ChannelWideTypes.Contains(item.Type));

        int count = await range.CountAsync(cancellationToken);

        var messages = await range
            .Where(item => item.Type == "message.created" && item.ChannelId != null)
            .GroupBy(item => item.ChannelId!.Value)
            .Select(group => new PollChannelActivity(group.Key, group.Count()))
            .ToListAsync(cancellationToken);

        var data = await EventDispatcher.HydrateAsync(services, db, relevant, cancellationToken);
        var frames = relevant.Select(item => EventDispatcher.Describe(item, data)).ToList();

        return Outcome<PollResponse>.Success(new PollResponse(
            EventFrames.Version, Cursor(end), end < head, RetentionSeconds, frames,
            new PollActivity(count, messages.OrderBy(item => item.ChannelId).ToList())));
    }

    private int RetentionSeconds => config.Events.RetentionHours * 3600;

    private PollResponse Empty(long cursor, bool more) =>
        new(EventFrames.Version, Cursor(cursor), more, RetentionSeconds, [], new PollActivity(0, []));

    private static string Cursor(long sequence) => sequence.ToString(CultureInfo.InvariantCulture);

    private async Task<List<Guid>> VisibleChannelsAsync(Guid memberId, CancellationToken cancellationToken)
    {
        var rank = await administration.RankOfAsync(memberId, cancellationToken);
        var permissions = await access.ForMemberAsync(memberId, rank, cancellationToken);

        return permissions.Where(entry => entry.Value.ViewChannel).Select(entry => entry.Key).ToList();
    }
}
