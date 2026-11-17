// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

namespace Binguschat.Guild.Database.Models;

public sealed class Channel
{
    public Guid Id { get; set; } = Guid.NewGuid();
    public string Name { get; set; } = "";
    public string? Topic { get; set; }
    public string Type { get; set; } = "text";
    public int Position { get; set; }

    // Minimum seconds between messages from one member; 0 disables. Members who can manage messages are exempt.
    public int SlowmodeSeconds { get; set; }

    // Deleted channels disappear immediately; their messages stay until an explicit purge.
    public DateTimeOffset? DeletedAt { get; set; }

    // Set by the operator (ctl channels purge); the retention worker then removes the channel's content.
    public DateTimeOffset? PurgeRequestedAt { get; set; }
    public DateTimeOffset CreatedAt { get; set; } = DateTimeOffset.UtcNow;
    public Guid Version { get; set; } = Guid.NewGuid();
}
