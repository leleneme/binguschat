// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Text.Json;

namespace Binguschat.Guild.Models.Responses;

/// <summary>
/// A message or, once deleted, its tombstone (no content, attachments or mentions). `Cursor` is the
/// creation event's sequence, as a string; history is ordered by it. `Mentions` lists the members
/// mentioned as <c>&lt;@member-id&gt;</c>. `ReplyTo` previews the message this one replies to, if any.
/// `Reactions` are in the order each emoji was first added; `Me` is the requesting member's, and always
/// false in events, which every viewer shares. `Kind` is <c>default</c> for members' messages; any other kind
/// is a system entry (see <see cref="MessageKinds"/>), whose `ReplyTo` is the message it refers to and whose
/// `Data` (a JSON object, or null) holds its details. `Pinned` says whether the message is in its channel's pins.
/// `Embeds` are the previews of its links, in their order; they come after the message, with their own event.
/// </summary>
public sealed record MessageResponse(
    Guid Id,
    Guid ChannelId,
    Guid AuthorMemberId,
    Guid ClientMessageId,
    string? Content,
    int Revision,
    string Cursor,
    DateTimeOffset CreatedAt,
    DateTimeOffset? EditedAt,
    bool Deleted,
    IReadOnlyList<AttachmentResponse> Attachments,
    IReadOnlyList<Guid> Mentions,
    MessageReplyResponse? ReplyTo,
    IReadOnlyList<ReactionResponse> Reactions,
    bool Pinned,
    string Kind,
    JsonElement? Data,
    IReadOnlyList<EmbedResponse> Embeds);

/// <summary>
/// The replied-to message: its cursor, author and the start of its content, cut to at most
/// <see cref="MessageReplyResponse.MaxExcerpt"/> characters without splitting a mention. A deleted target
/// has no excerpt.
/// </summary>
public sealed record MessageReplyResponse(Guid Id, string Cursor, Guid AuthorMemberId, string? Excerpt, bool Deleted)
{
    public const int MaxExcerpt = 200;
}

/// <summary>How many members reacted with an emoji, and whether the member it is described for is one of them.</summary>
public sealed record ReactionResponse(string Emoji, int Count, bool Me);

/// <summary>
/// The data of a <c>message.reactions_updated</c> event: the message's reactions after <c>MemberId</c> added or
/// removed one, with <c>Me</c> describing that member.
/// </summary>
public sealed record MessageReactionsEventData(Guid MessageId, Guid MemberId, IReadOnlyList<ReactionResponse> Reactions);

/// <summary>
/// A pinned message. `Cursor` is the pinning event's sequence, as a string: a channel's pins are listed newest
/// first by it.
/// </summary>
public sealed record PinResponse(string Cursor, Guid PinnedByMemberId, DateTimeOffset PinnedAt, MessageResponse Message);

public sealed record MessageUnpinnedEventData(Guid MessageId);
