// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Text.Json.Serialization;

namespace Binguschat.Guild.Services.Voice;

public sealed record ListParticipantsRequest(string Room);

public sealed record ListParticipantsResponse(IReadOnlyList<LiveKitParticipant>? Participants);

public sealed record LiveKitParticipant(
    string Sid,
    string Identity,
    [property: JsonConverter(typeof(LiveKitEnumConverter))] string? State,
    string? Name,
    LiveKitPermission? Permission,
    IReadOnlyList<LiveKitTrack>? Tracks);

public sealed record LiveKitTrack(
    string Sid,
    [property: JsonConverter(typeof(LiveKitEnumConverter))] string? Type,
    [property: JsonConverter(typeof(LiveKitSourceConverter))] string? Source,
    bool Muted);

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

public sealed record CreateRoomRequest(string Name, int MaxParticipants);

public sealed record LiveKitRoom(string? Name);

public sealed record DeleteRoomRequest(string Room);

public sealed record EmptyResponse;

public sealed record TwirpError(string? Code, string? Msg);

/// <summary>A webhook LiveKit posts to the guild.</summary>
public sealed record LiveKitWebhook(
    string? Event,
    LiveKitWebhookRoom? Room,
    LiveKitParticipant? Participant,
    LiveKitTrack? Track);

public sealed record LiveKitWebhookRoom(string? Name);

public static class LiveKitEvents
{
    public const string ParticipantJoined = "participant_joined";
    public const string ParticipantLeft = "participant_left";
    public const string ParticipantConnectionAborted = "participant_connection_aborted";
    public const string TrackPublished = "track_published";
    public const string TrackUnpublished = "track_unpublished";
    public const string RoomFinished = "room_finished";
}
