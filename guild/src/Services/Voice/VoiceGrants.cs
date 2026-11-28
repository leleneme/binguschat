// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Guild.Models;

namespace Binguschat.Guild.Services.Voice;

/// <summary>What a participant may publish: the same rules for the token they join with and for later updates.</summary>
public static class VoiceGrants
{
    public static VideoGrant ForToken(string room, ChannelPermissions permissions, bool serverMuted)
    {
        var sources = Sources(permissions, serverMuted);

        return new VideoGrant
        {
            RoomJoin = true,
            Room = room,
            CanPublish = sources.Count > 0,
            CanSubscribe = true,
            CanPublishData = false,
            CanPublishSources = sources,
            CanUpdateOwnMetadata = false
        };
    }

    public static LiveKitPermission ForParticipant(ChannelPermissions permissions, bool serverMuted)
    {
        var sources = Sources(permissions, serverMuted);

        return new LiveKitPermission(
            CanSubscribe: true,
            CanPublish: sources.Count > 0,
            CanPublishData: false,
            CanPublishSources: sources.Select(LiveKitName).ToList(),
            CanUpdateMetadata: false);
    }

    private static List<string> Sources(ChannelPermissions permissions, bool serverMuted)
    {
        var sources = new List<string>();

        if (permissions.Speak && !serverMuted)
        {
            sources.Add(TrackSources.Microphone);
        }

        if (permissions.Video)
        {
            sources.Add(TrackSources.Camera);
        }

        if (permissions.Stream)
        {
            sources.Add(TrackSources.ScreenShare);
            sources.Add(TrackSources.ScreenShareAudio);
        }

        return sources;
    }

    private static string LiveKitName(string source) => source.ToUpperInvariant();
}
