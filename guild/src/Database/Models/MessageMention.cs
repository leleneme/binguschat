// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

namespace Binguschat.Guild.Database.Models;

/// <summary>A member mentioned in a message as <c>&lt;@member-id&gt;</c>; kept in sync on send, edit and delete.</summary>
public sealed class MessageMention
{
    public Guid MessageId { get; set; }
    public Guid MemberId { get; set; }
}
