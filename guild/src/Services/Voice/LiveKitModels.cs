// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

namespace Binguschat.Guild.Services.Voice;

public sealed record ListParticipantsRequest(string Room);

public sealed record ListParticipantsResponse(IReadOnlyList<LiveKitParticipant>? Participants);

public sealed record LiveKitParticipant(
    string Sid,
    string Identity,
    string? State,
    string? Name,
    LiveKitPermission? Permission,
    IReadOnlyList<LiveKitTrack>? Tracks);

public sealed record LiveKitTrack(string Sid, string? Type, string? Source, bool Muted);

/// <summary>Publishing sources use LiveKit's enum names, such as <see cref="LiveKitSources.Microphone"/>.</summary>
public sealed record LiveKitPermission(
    bool CanSubscribe,
    bool CanPublish,
    bool CanPublishData,
    IReadOnlyList<string> CanPublishSources,
    bool CanUpdateMetadata);

public static class LiveKitSources
{
    public const string Microphone = "MICROPHONE";
    public const string Camera = "CAMERA";
    public const string ScreenShare = "SCREEN_SHARE";
    public const string ScreenShareAudio = "SCREEN_SHARE_AUDIO";
}

public sealed record RemoveParticipantRequest(string Room, string Identity);

public sealed record UpdateParticipantRequest(string Room, string Identity, LiveKitPermission Permission);

public sealed record UpdateParticipantResponse(
    string Sid,
    string Identity,
    LiveKitPermission? Permission);

public sealed record MutePublishedTrackRequest(string Room, string Identity, string TrackSid, bool Muted);

public sealed record MutePublishedTrackResponse(LiveKitTrack? Track);

public sealed record DeleteRoomRequest(string Room);

public sealed record EmptyResponse;
