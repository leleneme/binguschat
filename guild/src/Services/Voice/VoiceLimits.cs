// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

namespace Binguschat.Guild.Services.Voice;

public static class VoiceLimits
{
    public const int MaxParticipants = 20;

    public static readonly TimeSpan TokenLifetime = TimeSpan.FromMinutes(10);
}

public static class VoiceRooms
{
    public static string Name(Guid guildId, Guid channelId) => $"{guildId}:{channelId}";

    /// <summary>The channel of a room of this guild; null for any other room name.</summary>
    public static Guid? ChannelOf(Guid guildId, string? room)
    {
        string[] parts = room?.Split(':') ?? [];

        return parts.Length == 2 && Guid.TryParse(parts[0], out var guild) && guild == guildId &&
            Guid.TryParse(parts[1], out var channel) && Name(guild, channel) == room ? channel : null;
    }
}

/// <summary>Track sources as they appear in access token grants.</summary>
public static class TrackSources
{
    public const string Microphone = "microphone";
    public const string Camera = "camera";
    public const string ScreenShare = "screen_share";
    public const string ScreenShareAudio = "screen_share_audio";
}
