// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

namespace Binguschat.Guild.Services.Events;

/// <summary>
/// Frames sent on the event socket (protocol version 1). Cursors are event sequences encoded as strings.
/// Delivery is at least once: clients deduplicate by cursor and ignore revisions older than they have.
/// </summary>
public static class EventFrames
{
    public const int Version = 1;

    /// <summary>
    /// First frame. Every event after <c>Cursor</c> follows, in order: replayed ones first when
    /// <c>Resumed</c>, then live ones.
    /// </summary>
    public sealed record Ready(int V, string Op, string Cursor, bool Resumed, Guid MemberId, Guid SessionId);

    /// <summary>
    /// A durable event. <c>Data</c> is built from current state when delivered, so it never contains content
    /// that has since been deleted; it is null when the resource no longer exists.
    /// </summary>
    public sealed record Event(int V, string Op, string Cursor, string Type, Guid? ChannelId, Guid? ResourceId, int? Revision, object? Data);
}
