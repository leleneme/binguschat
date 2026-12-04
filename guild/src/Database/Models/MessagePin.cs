// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

namespace Binguschat.Guild.Database.Models;

/// <summary>A pinned message. <c>Sequence</c> is the pinning event's, and orders the channel's pins.</summary>
public sealed class MessagePin
{
    public Guid MessageId { get; set; }
    public Guid ChannelId { get; set; }
    public Guid PinnedByMemberId { get; set; }
    public long Sequence { get; set; }
    public DateTimeOffset PinnedAt { get; set; }
}
