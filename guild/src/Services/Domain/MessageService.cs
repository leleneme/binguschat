// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Globalization;
using System.Text.Json;
using System.Text.RegularExpressions;
using Binguschat.Guild.Database;
using Binguschat.Guild.Database.Models;
using Binguschat.Guild.Http;
using Binguschat.Guild.Models;
using Binguschat.Guild.Models.Requests;
using Binguschat.Guild.Models.Responses;
using Binguschat.Guild.Services.Attachments;
using Binguschat.Guild.Services.Embeds;
using Binguschat.Guild.Services.Typing;
using Microsoft.EntityFrameworkCore;

namespace Binguschat.Guild.Services.Domain;

public sealed record SentMessage(MessageResponse Message, bool Created);

public sealed partial class MessageService(
    GuildDbContext db, GuildAdministration administration, ChannelAccess access, AttachmentService attachments, TypingBroadcaster typing,
    EmbedWorker embeds)
{
    public const int MaxPageSize = 100;

    public const int BurstMessages = 10;
    public static readonly TimeSpan BurstWindow = TimeSpan.FromSeconds(5);

    public static readonly ApiFailure NotFound = new(404, "message_not_found", "Message not found");
    public static readonly ApiFailure Conflict = new(409, "message_conflict", "A different message was already sent with this client_message_id");
    public static readonly ApiFailure RevisionConflict = new(409, "revision_conflict", "The message changed since that revision; reload it and retry");
    public static readonly ApiFailure NotAuthor = new(403, "not_message_author", "Only the author can edit a message");
    public static readonly ApiFailure InvalidReply = new(422, "invalid_reply", "Replies must target a member's message in the same channel");
    public static readonly ApiFailure SystemMessage = new(422, "system_message",
        "System messages cannot be edited, replied to, reacted to or pinned");
    public static readonly ApiFailure InvalidEmoji = new(422, "invalid_emoji", "Reactions must be a single emoji or a custom emoji of this guild");
    public static readonly ApiFailure TooManyReactions = new(422, "too_many_reactions",
        $"A message can have at most {MessageReactionRules.MaxEmojisPerMessage} different reactions");

    public const int BurstReactions = 20;

    public const int MaxMentions = 50;

    [GeneratedRegex("<@([0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12})>")]
    private static partial Regex MentionPattern();

    /// <summary>History, newest first before a cursor (or from the latest), or oldest first after one.</summary>
    public async Task<Outcome<IReadOnlyList<MessageResponse>>> ListAsync(
        Guid memberId, Guid channelId, long? before, long? after, int limit, CancellationToken cancellationToken)
    {
        if (await administration.LoadActorAsync(memberId, cancellationToken) is not { } actor)
        {
            return Outcome<IReadOnlyList<MessageResponse>>.Fail(GuildSessionService.InvalidSession);
        }

        var permissions = await access.InChannelAsync(actor, channelId, cancellationToken);

        if (permissions is not { ViewChannel: true })
        {
            return Outcome<IReadOnlyList<MessageResponse>>.Fail(ChannelService.NotFound);
        }

        if (await IsVoiceAsync(channelId, cancellationToken))
        {
            return Outcome<IReadOnlyList<MessageResponse>>.Fail(ChannelService.NotATextChannel);
        }

        if (!permissions.ReadHistory)
        {
            return Outcome<IReadOnlyList<MessageResponse>>.Fail(GuildAdministration.MissingPermission);
        }

        var messages = db.Messages.Where(message => message.ChannelId == channelId);
        int take = Math.Clamp(limit, 1, MaxPageSize);

        var page = after is { } start
            ? await messages.Where(message => message.CreatedSequence > start).OrderBy(message => message.CreatedSequence)
                .Take(take).ToListAsync(cancellationToken)
            : await messages.Where(message => before == null || message.CreatedSequence < before)
                .OrderByDescending(message => message.CreatedSequence).Take(take).ToListAsync(cancellationToken);

        return Outcome<IReadOnlyList<MessageResponse>>.Success(await DescribeAsync(page, actor.MemberId, cancellationToken));
    }

    /// <summary>
    /// Sends a message. A retry with the same client_message_id, content, attachments and reply target
    /// returns the original (Created = false); anything different is a conflict.
    /// </summary>
    public async Task<Outcome<SentMessage>> SendAsync(
        Guid actorId, Guid channelId, SendMessageRequest request, CancellationToken cancellationToken)
    {
        var sent = await SaveAsync(actorId, channelId, request, cancellationToken);

        if (sent is { Failure: null, Value: { Created: true } saved })
        {
            embeds.Enqueue(saved.Message);
        }

        return sent;
    }

    private Task<Outcome<SentMessage>> SaveAsync(
        Guid actorId, Guid channelId, SendMessageRequest request, CancellationToken cancellationToken) =>
        administration.RunAsync<SentMessage>(actorId, async (actor, now) =>
        {
            var (channel, permissions, failure) = await UsableChannelAsync(actor, channelId, cancellationToken);

            if (failure is not null)
            {
                return Outcome<SentMessage>.Fail(failure);
            }

            // Access was rechecked above, so a retry never returns a message the sender can no longer reach.
            var existing = await db.Messages.SingleOrDefaultAsync(message => message.AuthorMemberId == actor.MemberId &&
                message.ChannelId == channelId && message.ClientMessageId == request.ClientMessageId, cancellationToken);

            var attachmentIds = request.AttachmentIds ?? [];

            if (existing is not null)
            {
                var original = (await DescribeAsync([existing], actor.MemberId, cancellationToken))[0];
                bool same = existing.DeletedAt is null && existing.Content == request.Content &&
                    existing.ReplyToId == request.ReplyToId &&
                    original.Attachments.Select(item => item.Id).SequenceEqual(attachmentIds);

                return same ? Outcome<SentMessage>.Success(new SentMessage(original, false)) : Outcome<SentMessage>.Fail(Conflict);
            }

            if (request.ReplyToId is { } replyToId &&
                !await db.Messages.AnyAsync(item => item.Id == replyToId && item.ChannelId == channelId &&
                    item.Kind == MessageKinds.Default, cancellationToken))
            {
                return Outcome<SentMessage>.Fail(InvalidReply);
            }

            if (await RateLimitAsync(actor, channel!, permissions!, now, cancellationToken) is { } limited)
            {
                return Outcome<SentMessage>.Fail(limited);
            }

            var message = new Message
            {
                ChannelId = channelId,
                AuthorMemberId = actor.MemberId,
                ClientMessageId = request.ClientMessageId,
                ReplyToId = request.ReplyToId,
                Content = request.Content,
                CreatedAt = now
            };

            // History is ordered by the creation event's sequence, never by clocks.
            message.CreatedSequence = await administration.EmitAsync(EventTypes.MessageCreated, now, cancellationToken,
                channelId: channelId, memberId: actor.MemberId, resourceId: message.Id, revision: message.Revision);

            db.Messages.Add(message);
            await db.SaveChangesAsync(cancellationToken);

            if (await attachments.AttachAsync(actor.MemberId, message.Id, channelId, attachmentIds, now, cancellationToken) is null)
            {
                return Outcome<SentMessage>.Fail(AttachmentService.Invalid);
            }

            await SetMentionsAsync(message, cancellationToken);
            return Outcome<SentMessage>.Success(new SentMessage((await DescribeAsync([message], actor.MemberId, cancellationToken))[0], true));
        }, cancellationToken);

    /// <summary>Edits the author's own message, if it is still at the expected revision.</summary>
    public async Task<Outcome<MessageResponse>> EditAsync(
        Guid actorId, Guid channelId, Guid messageId, EditMessageRequest request, CancellationToken cancellationToken)
    {
        var edited = await SaveEditAsync(actorId, channelId, messageId, request, cancellationToken);

        if (edited is { Failure: null, Value: { } saved })
        {
            embeds.Enqueue(saved);
        }

        return edited;
    }

    private Task<Outcome<MessageResponse>> SaveEditAsync(
        Guid actorId, Guid channelId, Guid messageId, EditMessageRequest request, CancellationToken cancellationToken) =>
        administration.RunAsync<MessageResponse>(actorId, async (actor, now) =>
        {
            var (_, _, failure) = await UsableChannelAsync(actor, channelId, cancellationToken);

            if (failure is not null)
            {
                return Outcome<MessageResponse>.Fail(failure);
            }

            var message = await db.Messages.SingleOrDefaultAsync(item =>
                item.Id == messageId && item.ChannelId == channelId && item.DeletedAt == null, cancellationToken);

            if (message is null)
            {
                return Outcome<MessageResponse>.Fail(NotFound);
            }

            if (message.Kind != MessageKinds.Default)
            {
                return Outcome<MessageResponse>.Fail(SystemMessage);
            }

            if (message.AuthorMemberId != actor.MemberId)
            {
                return Outcome<MessageResponse>.Fail(NotAuthor);
            }

            if (message.Revision != request.ExpectedRevision)
            {
                return Outcome<MessageResponse>.Fail(RevisionConflict);
            }

            message.Content = request.Content;
            message.Embeds = EmbedWorker.Keep(message.Embeds, request.Content);
            message.Revision++;
            message.EditedAt = now;

            await db.Messages.Where(item => item.Id == message.Id).ExecuteUpdateAsync(setters => setters
                .SetProperty(item => item.Content, message.Content)
                .SetProperty(item => item.Embeds, message.Embeds)
                .SetProperty(item => item.Revision, message.Revision)
                .SetProperty(item => item.EditedAt, now), cancellationToken);

            await SetMentionsAsync(message, cancellationToken);
            await administration.EmitAsync(EventTypes.MessageUpdated, now, cancellationToken,
                channelId: channelId, memberId: actor.MemberId, resourceId: message.Id, revision: message.Revision);

            return Outcome<MessageResponse>.Success((await DescribeAsync([message], actor.MemberId, cancellationToken))[0]);
        }, cancellationToken);

    /// <summary>
    /// Deletes a message, leaving a tombstone. Authors can delete their own; manage_messages allows deleting
    /// those of lower-ranked members. Deleting an already deleted message succeeds.
    /// </summary>
    public Task<Outcome<bool>> DeleteAsync(Guid actorId, Guid channelId, Guid messageId, CancellationToken cancellationToken) =>
        administration.RunAsync<bool>(actorId, async (actor, now) =>
        {
            var permissions = await access.InChannelAsync(actor, channelId, cancellationToken);
            var message = permissions is { ViewChannel: true }
                ? await db.Messages.SingleOrDefaultAsync(item => item.Id == messageId && item.ChannelId == channelId, cancellationToken)
                : null;

            if (permissions is { ViewChannel: true } && await IsVoiceAsync(channelId, cancellationToken))
            {
                return Outcome<bool>.Fail(ChannelService.NotATextChannel);
            }

            if (message is null)
            {
                return Outcome<bool>.Fail(permissions is { ViewChannel: true } ? NotFound : ChannelService.NotFound);
            }

            if (message.AuthorMemberId != actor.MemberId)
            {
                if (!permissions!.ManageMessages)
                {
                    return Outcome<bool>.Fail(GuildAdministration.MissingPermission);
                }

                if (!actor.Rank.Outranks(await administration.RankOfAsync(message.AuthorMemberId, cancellationToken)))
                {
                    return Outcome<bool>.Fail(GuildAdministration.InsufficientRank);
                }
            }

            if (message.DeletedAt is not null)
            {
                return Outcome<bool>.Success(true);
            }

            int revision = message.Revision + 1;

            await db.Messages.Where(item => item.Id == message.Id).ExecuteUpdateAsync(setters => setters
                .SetProperty(item => item.Content, (string?)null)
                .SetProperty(item => item.Data, (string?)null)
                .SetProperty(item => item.Embeds, (string?)null)
                .SetProperty(item => item.Revision, revision)
                .SetProperty(item => item.DeletedAt, now), cancellationToken);

            // Attachments stop being served now; the cleanup worker removes their files after commit.
            await db.Attachments.Where(item => item.MessageId == message.Id && item.DeletedAt == null)
                .ExecuteUpdateAsync(setters => setters.SetProperty(item => item.DeletedAt, now), cancellationToken);
            await db.MessageMentions.Where(item => item.MessageId == message.Id).ExecuteDeleteAsync(cancellationToken);
            await db.MessageReactions.Where(item => item.MessageId == message.Id).ExecuteDeleteAsync(cancellationToken);
            await db.MessageReactionCounts.Where(item => item.MessageId == message.Id).ExecuteDeleteAsync(cancellationToken);
            await db.MessagePins.Where(item => item.MessageId == message.Id).ExecuteDeleteAsync(cancellationToken);

            if (message.AuthorMemberId != actor.MemberId)
            {
                administration.Audit(actor.MemberId, "message.delete", now, targetMemberId: message.AuthorMemberId, targetChannelId: channelId);
            }

            await administration.EmitAsync(EventTypes.MessageDeleted, now, cancellationToken,
                channelId: channelId, memberId: message.AuthorMemberId, resourceId: message.Id, revision: revision);

            return Outcome<bool>.Success(true);
        }, cancellationToken);

    /// <summary>
    /// Adds the member's reaction with <paramref name="emoji"/>, or removes it. Doing what is already done
    /// succeeds without an event. Requires view_channel, read_history and send_messages.
    /// </summary>
    public Task<Outcome<bool>> ReactAsync(
        Guid actorId, Guid channelId, Guid messageId, string emoji, bool add, CancellationToken cancellationToken) =>
        EmojiRules.ParseReaction(emoji) is null && !MessageReactionRules.IsEmoji(emoji) ? Task.FromResult(Outcome<bool>.Fail(InvalidEmoji)) :
        administration.RunAsync<bool>(actorId, async (actor, now) =>
        {
            var (_, permissions, failure) = await UsableChannelAsync(actor, channelId, cancellationToken);

            if (failure is not null)
            {
                return Outcome<bool>.Fail(failure);
            }

            if (!permissions!.ReadHistory)
            {
                return Outcome<bool>.Fail(GuildAdministration.MissingPermission);
            }

            var kind = await db.Messages.Where(item => item.Id == messageId && item.ChannelId == channelId && item.DeletedAt == null)
                .Select(item => item.Kind).SingleOrDefaultAsync(cancellationToken);

            if (kind is null)
            {
                return Outcome<bool>.Fail(NotFound);
            }

            if (kind != MessageKinds.Default)
            {
                return Outcome<bool>.Fail(SystemMessage);
            }

            // Reactions with an emoji that was since deleted can still be taken back.
            if (add && EmojiRules.ParseReaction(emoji) is { } emojiId &&
                !await db.GuildEmojis.AnyAsync(item => item.Id == emojiId, cancellationToken))
            {
                return Outcome<bool>.Fail(InvalidEmoji);
            }

            var reaction = await db.MessageReactions.SingleOrDefaultAsync(item =>
                item.MessageId == messageId && item.MemberId == actor.MemberId && item.Emoji == emoji, cancellationToken);

            if ((reaction is not null) == add)
            {
                return Outcome<bool>.Success(true);
            }

            if (await ReactionLimitAsync(actor, now, cancellationToken) is { } limited)
            {
                return Outcome<bool>.Fail(limited);
            }

            var count = await db.MessageReactionCounts.SingleOrDefaultAsync(item =>
                item.MessageId == messageId && item.Emoji == emoji, cancellationToken);

            if (add && count is null &&
                await db.MessageReactionCounts.CountAsync(item => item.MessageId == messageId, cancellationToken) >=
                MessageReactionRules.MaxEmojisPerMessage)
            {
                return Outcome<bool>.Fail(TooManyReactions);
            }

            long sequence = await administration.EmitAsync(EventTypes.MessageReactionsUpdated, now, cancellationToken,
                channelId: channelId, memberId: actor.MemberId, resourceId: messageId);

            if (add)
            {
                db.MessageReactions.Add(new MessageReaction { MessageId = messageId, MemberId = actor.MemberId, Emoji = emoji, CreatedAt = now });

                if (count is null)
                {
                    db.MessageReactionCounts.Add(new MessageReactionCount { MessageId = messageId, Emoji = emoji, Count = 1, FirstSequence = sequence });
                }
                else
                {
                    count.Count++;
                    db.MessageReactionCounts.Update(count);
                }
            }
            else
            {
                db.MessageReactions.Remove(reaction!);

                // The last one takes the emoji's place with it: added again, it goes to the end.
                if (count!.Count <= 1)
                {
                    db.MessageReactionCounts.Remove(count);
                }
                else
                {
                    count.Count--;
                    db.MessageReactionCounts.Update(count);
                }
            }

            return Outcome<bool>.Success(true);
        }, cancellationToken);

    /// <summary>Tells the channel's viewers the member is typing, if they could send there.</summary>
    public async Task<Outcome<bool>> TypingAsync(Guid memberId, Guid channelId, CancellationToken cancellationToken)
    {
        if (await administration.LoadActorAsync(memberId, cancellationToken) is not { } actor)
        {
            return Outcome<bool>.Fail(GuildSessionService.InvalidSession);
        }

        var (_, _, failure) = await UsableChannelAsync(actor, channelId, cancellationToken);

        if (failure is not null)
        {
            return Outcome<bool>.Fail(failure);
        }

        typing.Publish(new TypingStarted(channelId, memberId));
        return Outcome<bool>.Success(true);
    }

    // A live text channel where the actor can see and send.
    private async Task<(Channel? Channel, ChannelPermissions? Permissions, ApiFailure? Failure)> UsableChannelAsync(
        Actor actor, Guid channelId, CancellationToken cancellationToken)
    {
        var channel = await db.Channels.SingleOrDefaultAsync(item => item.Id == channelId && item.DeletedAt == null, cancellationToken);
        var permissions = channel is null ? null : await access.InChannelAsync(actor, channelId, cancellationToken);

        if (channel is null || permissions is not { ViewChannel: true })
        {
            return (null, null, ChannelService.NotFound);
        }

        if (channel.Type == ChannelTypes.Voice)
        {
            return (null, null, ChannelService.NotATextChannel);
        }

        return permissions.SendMessages ? (channel, permissions, null) : (null, null, GuildAdministration.MissingPermission);
    }

    private Task<bool> IsVoiceAsync(Guid channelId, CancellationToken cancellationToken) =>
        db.Channels.AnyAsync(channel => channel.Id == channelId && channel.Type == ChannelTypes.Voice, cancellationToken);

    private async Task<ApiFailure?> RateLimitAsync(
        Actor actor, Channel channel, ChannelPermissions permissions, DateTimeOffset now, CancellationToken cancellationToken)
    {
        // Moderators of the channel are exempt from its slowmode, not from the per-member burst limit.
        if (channel.SlowmodeSeconds > 0 && !permissions.ManageMessages)
        {
            var last = await db.Messages.Where(message => message.AuthorMemberId == actor.MemberId && message.ChannelId == channel.Id &&
                    message.Kind == MessageKinds.Default)
                .OrderByDescending(message => message.CreatedAt).Select(message => (DateTimeOffset?)message.CreatedAt)
                .FirstOrDefaultAsync(cancellationToken);

            if (last is { } previous && now - previous < TimeSpan.FromSeconds(channel.SlowmodeSeconds))
            {
                int wait = (int)Math.Ceiling((previous + TimeSpan.FromSeconds(channel.SlowmodeSeconds) - now).TotalSeconds);
                return new ApiFailure(429, "slowmode", "This channel limits how often you can send messages", RetryAfter: Math.Max(wait, 1));
            }
        }

        // The member's latest BurstMessages: if the oldest of them is still inside the window, the
        // next message must wait until it leaves.
        var latest = await db.Messages.Where(message => message.AuthorMemberId == actor.MemberId && message.Kind == MessageKinds.Default)
            .OrderByDescending(message => message.CreatedAt).Select(message => message.CreatedAt)
            .Take(BurstMessages).ToListAsync(cancellationToken);

        if (latest.Count < BurstMessages || latest[^1] <= now - BurstWindow)
        {
            return null;
        }

        int retry = (int)Math.Ceiling((latest[^1] + BurstWindow - now).TotalSeconds);
        return new ApiFailure(429, "rate_limited", "You are sending messages too quickly", RetryAfter: Math.Max(retry, 1));
    }

    // Writes are serialized, so the member's latest reaction events are an exact count of recent changes.
    private async Task<ApiFailure?> ReactionLimitAsync(Actor actor, DateTimeOffset now, CancellationToken cancellationToken)
    {
        var since = now - BurstWindow;

        var latest = await db.GuildEvents
            .Where(item => item.CreatedAt > since && item.Type == EventTypes.MessageReactionsUpdated && item.MemberId == actor.MemberId)
            .OrderByDescending(item => item.CreatedAt).Select(item => item.CreatedAt)
            .Take(BurstReactions).ToListAsync(cancellationToken);

        if (latest.Count < BurstReactions)
        {
            return null;
        }

        int retry = (int)Math.Ceiling((latest[^1] + BurstWindow - now).TotalSeconds);
        return new ApiFailure(429, "rate_limited", "You are reacting too quickly", RetryAfter: Math.Max(retry, 1));
    }

    /// <summary>
    /// Builds responses with attachments, mentions, reply previews, reactions and pins. <c>Me</c> in reactions
    /// is <paramref name="viewerId"/>'s; without one it is always false.
    /// </summary>
    public async Task<IReadOnlyList<MessageResponse>> DescribeAsync(
        IReadOnlyList<Message> messages, Guid? viewerId, CancellationToken cancellationToken)
    {
        var ids = messages.Where(message => message.DeletedAt is null).Select(message => message.Id).ToList();
        var files = await attachments.ForMessagesAsync(ids, cancellationToken);

        var mentions = (await db.MessageMentions.Where(item => ids.Contains(item.MessageId)).ToListAsync(cancellationToken))
            .ToLookup(item => item.MessageId, item => item.MemberId);

        var replyIds = messages.Where(message => message.DeletedAt is null).Select(message => message.ReplyToId)
            .OfType<Guid>().Distinct().ToList();

        var replies = replyIds.Count == 0 ? [] : await db.Messages.Where(item => replyIds.Contains(item.Id))
            .Select(item => new { item.Id, item.CreatedSequence, item.AuthorMemberId, item.Content, item.DeletedAt })
            .ToDictionaryAsync(item => item.Id, item => new MessageReplyResponse(item.Id,
                item.CreatedSequence.ToString(CultureInfo.InvariantCulture), item.AuthorMemberId,
                item.DeletedAt is null ? Excerpt(item.Content) : null, item.DeletedAt is not null), cancellationToken);

        var reactions = await ReactionsAsync(ids.Select(id => (id, viewerId)).ToList(), cancellationToken);

        var pinned = ids.Count == 0 ? [] : await db.MessagePins.Where(item => ids.Contains(item.MessageId))
            .Select(item => item.MessageId).ToHashSetAsync(cancellationToken);

        return messages.Select(message => new MessageResponse(
            message.Id, message.ChannelId, message.AuthorMemberId, message.ClientMessageId,
            message.DeletedAt is null ? message.Content : null, message.Revision,
            message.CreatedSequence.ToString(CultureInfo.InvariantCulture),
            message.CreatedAt, message.EditedAt, message.DeletedAt is not null,
            files[message.Id].ToList(), mentions[message.Id].ToList(),
            message.DeletedAt is null && message.ReplyToId is { } reply ? replies.GetValueOrDefault(reply) : null,
            reactions.GetValueOrDefault((message.Id, viewerId)) ?? [], pinned.Contains(message.Id), message.Kind,
            message.DeletedAt is null && message.Data is { } data ? JsonDocument.Parse(data).RootElement.Clone() : null,
            EmbedWorker.Read(message.DeletedAt is null ? message.Embeds : null))).ToList();
    }

    /// <summary>
    /// Each message's reactions, in the order each emoji was first added, with <c>Me</c> for the member paired
    /// with it (none: always false).
    /// </summary>
    public async Task<Dictionary<(Guid MessageId, Guid? MemberId), IReadOnlyList<ReactionResponse>>> ReactionsAsync(
        IReadOnlyCollection<(Guid MessageId, Guid? MemberId)> pairs, CancellationToken cancellationToken)
    {
        var ids = pairs.Select(pair => pair.MessageId).Distinct().ToList();
        var members = pairs.Select(pair => pair.MemberId).OfType<Guid>().Distinct().ToList();

        var counts = ids.Count == 0 ? [] : await db.MessageReactionCounts.Where(item => ids.Contains(item.MessageId))
            .OrderBy(item => item.FirstSequence).ToListAsync(cancellationToken);

        var own = counts.Count == 0 || members.Count == 0 ? [] : await db.MessageReactions
            .Where(item => ids.Contains(item.MessageId) && members.Contains(item.MemberId))
            .Select(item => new { item.MessageId, item.MemberId, item.Emoji }).ToListAsync(cancellationToken);

        var reacted = own.Select(item => (item.MessageId, item.MemberId, item.Emoji)).ToHashSet();
        var byMessage = counts.ToLookup(item => item.MessageId);

        return pairs.Distinct().ToDictionary(pair => pair, pair => (IReadOnlyList<ReactionResponse>)byMessage[pair.MessageId]
            .Select(item => new ReactionResponse(item.Emoji, item.Count,
                pair.MemberId is { } member && reacted.Contains((pair.MessageId, member, item.Emoji))))
            .ToList());
    }

    // The first MaxExcerpt characters, backed off to before a mention the cut would split.
    private static string? Excerpt(string? content)
    {
        if (content is null)
        {
            return null;
        }

        int end = 0;
        int count = 0;

        foreach (var rune in content.EnumerateRunes())
        {
            if (count == MessageReplyResponse.MaxExcerpt)
            {
                break;
            }

            end += rune.Utf16SequenceLength;
            count++;
        }

        if (end == content.Length)
        {
            return content;
        }

        var excerpt = content[..end];
        int open = excerpt.LastIndexOf("<@", StringComparison.Ordinal);

        return open >= 0 && excerpt.IndexOf('>', open) < 0 ? excerpt[..open] : excerpt;
    }

    // Replaces the message's mentions with the active members its content mentions, up to MaxMentions.
    private async Task SetMentionsAsync(Message message, CancellationToken cancellationToken)
    {
        await db.MessageMentions.Where(item => item.MessageId == message.Id).ExecuteDeleteAsync(cancellationToken);

        var candidates = MentionPattern().Matches(message.Content ?? "")
            .Select(match => Guid.Parse(match.Groups[1].Value)).Distinct().Take(MaxMentions).ToList();

        if (candidates.Count == 0)
        {
            return;
        }

        var members = await db.Members.Where(member => candidates.Contains(member.Id) && member.State == MemberStates.Active)
            .Select(member => member.Id).ToListAsync(cancellationToken);

        db.MessageMentions.AddRange(members.Select(member => new MessageMention { MessageId = message.Id, MemberId = member }));
        await db.SaveChangesAsync(cancellationToken);
    }
}
