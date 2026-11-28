// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Guild.Services.Voice;

namespace Binguschat.Guild.Models.Responses;

/// <summary>What a client needs to connect to a voice channel's room.</summary>
public sealed record VoiceJoinResponse(string Url, string Token, DateTimeOffset ExpiresAt);

/// <summary>A member in a voice channel, as in the <c>voice</c> frame.</summary>
public sealed record VoiceStateResponse(
    Guid MemberId, Guid ChannelId, bool SelfMute, bool SelfDeaf, bool ServerMute, bool Camera, bool Screen)
{
    public static VoiceStateResponse Of(VoiceState state) =>
        new(state.MemberId, state.ChannelId, state.SelfMute, state.SelfDeaf, state.ServerMute, state.Camera, state.Screen);
}
