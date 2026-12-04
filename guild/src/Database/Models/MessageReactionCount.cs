// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

namespace Binguschat.Guild.Database.Models;

/// <summary>
/// How many members reacted to a message with an emoji, kept in step with <see cref="MessageReaction"/> in the
/// same transaction. The row exists while the count is above zero; <c>FirstSequence</c> is the event that
/// created it, so an emoji keeps its place until its last reaction goes.
/// </summary>
public sealed class MessageReactionCount
{
    public Guid MessageId { get; set; }
    public string Emoji { get; set; } = "";
    public int Count { get; set; }
    public long FirstSequence { get; set; }
}
