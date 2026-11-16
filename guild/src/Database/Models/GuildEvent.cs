// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

namespace Binguschat.Guild.Database.Models;

public sealed class GuildEvent
{
    public long Sequence { get; set; }
    public string Type { get; set; } = "";
    public Guid? ChannelId { get; set; }
    public Guid? MemberId { get; set; }
    public Guid? ResourceId { get; set; }
    public int? Revision { get; set; }
    public DateTimeOffset CreatedAt { get; set; } = DateTimeOffset.UtcNow;
}
