// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Text.Json;
using System.Text.Json.Serialization;
using Binguschat.Guild.Configuration;
using Jose;

namespace Binguschat.Guild.Services.Voice;

/// <summary>The <c>video</c> claim of a LiveKit access token.</summary>
public sealed record VideoGrant
{
    [JsonPropertyName("roomJoin")] public bool? RoomJoin { get; init; }
    [JsonPropertyName("room")] public string? Room { get; init; }
    [JsonPropertyName("canPublish")] public bool? CanPublish { get; init; }
    [JsonPropertyName("canSubscribe")] public bool? CanSubscribe { get; init; }
    [JsonPropertyName("canPublishData")] public bool? CanPublishData { get; init; }
    [JsonPropertyName("canPublishSources")] public IReadOnlyList<string>? CanPublishSources { get; init; }
    [JsonPropertyName("canUpdateOwnMetadata")] public bool? CanUpdateOwnMetadata { get; init; }
    [JsonPropertyName("roomCreate")] public bool? RoomCreate { get; init; }
    [JsonPropertyName("roomList")] public bool? RoomList { get; init; }
    [JsonPropertyName("roomAdmin")] public bool? RoomAdmin { get; init; }
}

public sealed record VoiceToken(string Token, DateTimeOffset ExpiresAt);

/// <summary>Signs LiveKit access tokens with the guild's API secret (HS256).</summary>
public sealed class LiveKitTokens(AppConfig config)
{
    private static readonly TimeSpan ServerTokenLifetime = TimeSpan.FromMinutes(1);

    private static readonly JsonSerializerOptions Json = new() { DefaultIgnoreCondition = JsonIgnoreCondition.WhenWritingNull };

    /// <summary>A token for a participant: identity is the member ID.</summary>
    public VoiceToken ForParticipant(string identity, string name, VideoGrant grant, DateTimeOffset now) =>
        Sign(identity, name, grant, now, VoiceLimits.TokenLifetime);

    /// <summary>A token for the guild's own calls to a room's API.</summary>
    public string ForServer(string room, DateTimeOffset now) =>
        Sign(null, null, new VideoGrant { Room = room, RoomCreate = true, RoomList = true, RoomAdmin = true }, now, ServerTokenLifetime).Token;

    private VoiceToken Sign(string? identity, string? name, VideoGrant grant, DateTimeOffset now, TimeSpan lifetime)
    {
        var expires = now + lifetime;

        var claims = new Dictionary<string, object>
        {
            ["iss"] = config.Voice.ApiKey,
            ["nbf"] = now.ToUnixTimeSeconds(),
            ["exp"] = expires.ToUnixTimeSeconds(),
            ["video"] = grant
        };

        if (identity is not null)
        {
            claims["sub"] = identity;
        }

        if (name is not null)
        {
            claims["name"] = name;
        }

        var payload = JsonSerializer.Serialize(claims, Json);
        var token = JWT.Encode(payload, System.Text.Encoding.UTF8.GetBytes(config.Voice.ApiSecret), JwsAlgorithm.HS256);

        return new VoiceToken(token, expires);
    }
}
