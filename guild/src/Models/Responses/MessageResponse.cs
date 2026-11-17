// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

namespace Binguschat.Guild.Models.Responses;

/// <summary>
/// A message or, once deleted, its tombstone (no content, attachments or mentions). `Cursor` is the
/// creation event's sequence, as a string; history is ordered by it. `Mentions` lists the members
/// mentioned as <c>&lt;@member-id&gt;</c>.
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
    IReadOnlyList<Guid> Mentions);
