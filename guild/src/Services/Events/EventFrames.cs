// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Guild.Services.Presence;
using Binguschat.Guild.Services.Typing;
using Binguschat.Guild.Services.Voice;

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

    /// <summary>
    /// A member's voice state changed. Ephemeral: it has no cursor, is not in the event log and is not replayed.
    /// <c>ChannelId</c> is null once the member left voice.
    /// </summary>
    public sealed record Voice(
        int V, string Op, Guid MemberId, Guid? ChannelId, bool SelfMute, bool SelfDeaf, bool ServerMute, bool Camera, bool Screen)
    {
        public static Voice Of(VoiceState state) => new(
            Version, "voice", state.MemberId, state.ChannelId, state.SelfMute, state.SelfDeaf, state.ServerMute, state.Camera, state.Screen);

        public static Voice Left(VoiceState state) => new(Version, "voice", state.MemberId, null, false, false, false, false, false);
    }

    /// <summary>
    /// A member's presence changed: <c>online</c>, <c>idle</c>, <c>dnd</c> or <c>offline</c>. Ephemeral, like
    /// <see cref="Voice"/>.
    /// </summary>
    public sealed record Presence(int V, string Op, Guid MemberId, string Status)
    {
        public static Presence Of(MemberPresence presence) => new(Version, "presence", presence.MemberId, presence.Status);
    }

    /// <summary>A member is typing in the channel, for about 10 seconds or until their next message. Ephemeral.</summary>
    public sealed record Typing(int V, string Op, Guid ChannelId, Guid MemberId)
    {
        public static Typing Of(TypingStarted typing) => new(Version, "typing", typing.ChannelId, typing.MemberId);
    }
}
