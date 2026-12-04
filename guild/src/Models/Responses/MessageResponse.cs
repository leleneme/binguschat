// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

namespace Binguschat.Guild.Models.Responses;

/// <summary>
/// A message or, once deleted, its tombstone (no content, attachments or mentions). `Cursor` is the
/// creation event's sequence, as a string; history is ordered by it. `Mentions` lists the members
/// mentioned as <c>&lt;@member-id&gt;</c>. `ReplyTo` previews the message this one replies to, if any.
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
    MessageReplyResponse? ReplyTo);

/// <summary>
/// The replied-to message: its cursor, author and the start of its content, cut to at most
/// <see cref="MessageReplyResponse.MaxExcerpt"/> characters without splitting a mention. A deleted target
/// has no excerpt.
/// </summary>
public sealed record MessageReplyResponse(Guid Id, string Cursor, Guid AuthorMemberId, string? Excerpt, bool Deleted)
{
    public const int MaxExcerpt = 200;
}
