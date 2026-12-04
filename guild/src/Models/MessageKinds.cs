// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

namespace Binguschat.Guild.Models;

/// <summary>
/// What a message is. Members write <see cref="Default"/> messages; every other kind is a system entry the
/// guild writes into the channel's history. A system entry has no content or attachments: its author is the
/// member it is about, <c>ReplyToId</c> the message it refers to (if any), and anything else is in <c>Data</c>.
/// System entries cannot be edited, replied to, reacted to or pinned, and search skips them.
/// </summary>
public static class MessageKinds
{
    public const string Default = "default";

    /// <summary>The author pinned the message in <c>ReplyToId</c>.</summary>
    public const string Pin = "pin";

    public const int MaxLength = 32;
}
