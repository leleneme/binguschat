// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Globalization;
using Binguschat.Guild.Database.Models;
using Binguschat.Guild.Http;
using Binguschat.Guild.Models;
using Binguschat.Guild.Models.Responses;
using Microsoft.EntityFrameworkCore;

namespace Binguschat.Guild.Services.Domain;

public sealed partial class MessageService
{
    /// <summary>A channel's pins, newest first, before a pin's cursor (or from the latest).</summary>
    public async Task<Outcome<IReadOnlyList<PinResponse>>> ListPinsAsync(
        Guid memberId, Guid channelId, long? before, int limit, CancellationToken cancellationToken)
    {
        if (await administration.LoadActorAsync(memberId, cancellationToken) is not { } actor)
        {
            return Outcome<IReadOnlyList<PinResponse>>.Fail(GuildSessionService.InvalidSession);
        }

        var permissions = await access.InChannelAsync(actor, channelId, cancellationToken);

        if (permissions is not { ViewChannel: true })
        {
            return Outcome<IReadOnlyList<PinResponse>>.Fail(ChannelService.NotFound);
        }

        if (await IsVoiceAsync(channelId, cancellationToken))
        {
            return Outcome<IReadOnlyList<PinResponse>>.Fail(ChannelService.NotATextChannel);
        }

        if (!permissions.ReadHistory)
        {
            return Outcome<IReadOnlyList<PinResponse>>.Fail(GuildAdministration.MissingPermission);
        }

        var pins = await db.MessagePins.Where(pin => pin.ChannelId == channelId && (before == null || pin.Sequence < before))
            .OrderByDescending(pin => pin.Sequence).Take(Math.Clamp(limit, 1, MaxPageSize)).ToListAsync(cancellationToken);

        return Outcome<IReadOnlyList<PinResponse>>.Success(await DescribePinsAsync(pins, actor.MemberId, cancellationToken));
    }

    /// <summary>
    /// Pins a member's message, or unpins it. Pinning also writes a <see cref="MessageKinds.Pin"/> entry into the
    /// channel, mentioning the message's author when someone else pinned it. Doing what is already done succeeds
    /// without an event. Requires view_channel, read_history and manage_messages.
    /// </summary>
    public Task<Outcome<bool>> PinAsync(Guid actorId, Guid channelId, Guid messageId, bool pin, CancellationToken cancellationToken) =>
        administration.RunAsync<bool>(actorId, async (actor, now) =>
        {
            var permissions = await access.InChannelAsync(actor, channelId, cancellationToken);
            var channel = permissions is { ViewChannel: true }
                ? await db.Channels.SingleOrDefaultAsync(item => item.Id == channelId && item.DeletedAt == null, cancellationToken)
                : null;

            if (channel is null)
            {
                return Outcome<bool>.Fail(ChannelService.NotFound);
            }

            if (channel.Type == ChannelTypes.Voice)
            {
                return Outcome<bool>.Fail(ChannelService.NotATextChannel);
            }

            if (permissions is not { ReadHistory: true, ManageMessages: true })
            {
                return Outcome<bool>.Fail(GuildAdministration.MissingPermission);
            }

            var message = await db.Messages.SingleOrDefaultAsync(item =>
                item.Id == messageId && item.ChannelId == channelId && item.DeletedAt == null, cancellationToken);

            if (message is null)
            {
                return Outcome<bool>.Fail(NotFound);
            }

            if (message.Kind != MessageKinds.Default)
            {
                return Outcome<bool>.Fail(SystemMessage);
            }

            var existing = await db.MessagePins.SingleOrDefaultAsync(item => item.MessageId == messageId, cancellationToken);

            if ((existing is not null) == pin)
            {
                return Outcome<bool>.Success(true);
            }

            if (!pin)
            {
                db.MessagePins.Remove(existing!);
                await administration.EmitAsync(EventTypes.MessageUnpinned, now, cancellationToken,
                    channelId: channelId, memberId: actor.MemberId, resourceId: messageId);

                return Outcome<bool>.Success(true);
            }

            long sequence = await administration.EmitAsync(EventTypes.MessagePinned, now, cancellationToken,
                channelId: channelId, memberId: actor.MemberId, resourceId: messageId);

            db.MessagePins.Add(new MessagePin
            {
                MessageId = messageId, ChannelId = channelId, PinnedByMemberId = actor.MemberId, Sequence = sequence, PinnedAt = now
            });

            var notice = new Message
            {
                ChannelId = channelId,
                AuthorMemberId = actor.MemberId,
                ClientMessageId = Guid.NewGuid(),
                Kind = MessageKinds.Pin,
                ReplyToId = messageId,
                CreatedAt = now
            };

            notice.CreatedSequence = await administration.EmitAsync(EventTypes.MessageCreated, now, cancellationToken,
                channelId: channelId, memberId: actor.MemberId, resourceId: notice.Id, revision: notice.Revision);

            db.Messages.Add(notice);

            // The author hears about it like a mention: badges, notifications and polls already follow mentions.
            if (message.AuthorMemberId != actor.MemberId &&
                await db.Members.AnyAsync(item => item.Id == message.AuthorMemberId && item.State == MemberStates.Active, cancellationToken))
            {
                db.MessageMentions.Add(new MessageMention { MessageId = notice.Id, MemberId = message.AuthorMemberId });
            }

            return Outcome<bool>.Success(true);
        }, cancellationToken);

    public async Task<IReadOnlyList<PinResponse>> DescribePinsAsync(
        IReadOnlyList<MessagePin> pins, Guid? viewerId, CancellationToken cancellationToken)
    {
        var ids = pins.Select(pin => pin.MessageId).ToList();
        var rows = await db.Messages.Where(item => ids.Contains(item.Id)).ToListAsync(cancellationToken);
        var messages = (await DescribeAsync(rows, viewerId, cancellationToken)).ToDictionary(item => item.Id);

        return pins.Where(pin => messages.ContainsKey(pin.MessageId)).Select(pin => new PinResponse(
            pin.Sequence.ToString(CultureInfo.InvariantCulture), pin.PinnedByMemberId, pin.PinnedAt, messages[pin.MessageId])).ToList();
    }
}
