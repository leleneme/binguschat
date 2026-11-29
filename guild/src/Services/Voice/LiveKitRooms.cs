// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Net;
using System.Net.Http.Headers;
using System.Text;
using System.Text.Json;
using System.Text.Json.Serialization;
using Binguschat.Guild.Configuration;
using Binguschat.Guild.Http;
using Binguschat.Guild.Models;

namespace Binguschat.Guild.Services.Voice;

/// <summary>
/// LiveKit's RoomService over its Twirp JSON API. LiveKit being unreachable, slow or rejecting the guild's
/// credentials is <see cref="Unavailable"/>; a missing participant is <see cref="ParticipantNotFound"/>.
/// </summary>
public sealed class LiveKitRooms(HttpClient client, LiveKitTokens tokens, ILogger<LiveKitRooms> logger)
{
    public static readonly TimeSpan Timeout = TimeSpan.FromSeconds(5);

    public static readonly ApiFailure Unavailable = new(503, "voice_unavailable", "Voice is temporarily unavailable");
    public static readonly ApiFailure ParticipantNotFound = new(404, "participant_not_found", "That member is not in the voice channel");

    private const string ServicePath = "twirp/livekit.RoomService/";

    private static readonly JsonSerializerOptions RequestJson = new()
    {
        PropertyNamingPolicy = JsonNamingPolicy.SnakeCaseLower,
        DefaultIgnoreCondition = JsonIgnoreCondition.WhenWritingNull
    };

    public static void Configure(IServiceProvider services, HttpClient client)
    {
        var voice = services.GetRequiredService<AppConfig>().Voice;

        if (voice.Enabled)
        {
            client.BaseAddress = new Uri(voice.ApiUrl.TrimEnd('/') + "/");
        }

        client.Timeout = Timeout;
    }

    /// <summary>The participants in a room; a room that does not exist has none.</summary>
    public async Task<Outcome<IReadOnlyList<LiveKitParticipant>>> ListParticipantsAsync(string room, CancellationToken cancellationToken)
    {
        var result = await CallAsync<ListParticipantsResponse>("ListParticipants", room, new ListParticipantsRequest(room), cancellationToken);

        if (result.Failure is { } failure)
        {
            return failure == ParticipantNotFound
                ? Outcome<IReadOnlyList<LiveKitParticipant>>.Success([])
                : Outcome<IReadOnlyList<LiveKitParticipant>>.Fail(failure);
        }

        return Outcome<IReadOnlyList<LiveKitParticipant>>.Success(result.Value!.Participants ?? []);
    }

    public Task<Outcome<EmptyResponse>> RemoveParticipantAsync(string room, string identity, CancellationToken cancellationToken) =>
        CallAsync<EmptyResponse>("RemoveParticipant", room, new RemoveParticipantRequest(room, identity), cancellationToken);

    public Task<Outcome<UpdateParticipantResponse>> UpdatePermissionAsync(
        string room, string identity, LiveKitPermission permission, CancellationToken cancellationToken) =>
        CallAsync<UpdateParticipantResponse>("UpdateParticipant", room, new UpdateParticipantRequest(room, identity, permission), cancellationToken);

    public Task<Outcome<MutePublishedTrackResponse>> MuteTrackAsync(
        string room, string identity, string trackSid, bool muted, CancellationToken cancellationToken) =>
        CallAsync<MutePublishedTrackResponse>("MutePublishedTrack", room, new MutePublishedTrackRequest(room, identity, trackSid, muted), cancellationToken);

    /// <summary>Opens the room with a participant cap LiveKit enforces itself. A room that exists is left as it is.</summary>
    public Task<Outcome<LiveKitRoom>> CreateRoomAsync(string room, int maxParticipants, CancellationToken cancellationToken) =>
        CallAsync<LiveKitRoom>("CreateRoom", room, new CreateRoomRequest(room, maxParticipants), cancellationToken);

    /// <summary>Closes the room and disconnects everyone in it. A room that does not exist is already closed.</summary>
    public async Task<Outcome<EmptyResponse>> DeleteRoomAsync(string room, CancellationToken cancellationToken)
    {
        var result = await CallAsync<EmptyResponse>("DeleteRoom", room, new DeleteRoomRequest(room), cancellationToken);
        return result.Failure == ParticipantNotFound ? Outcome<EmptyResponse>.Success(new EmptyResponse()) : result;
    }

    private async Task<Outcome<T>> CallAsync<T>(string method, string room, object request, CancellationToken cancellationToken)
    {
        try
        {
            using var message = new HttpRequestMessage(HttpMethod.Post, ServicePath + method)
            {
                Content = new StringContent(JsonSerializer.Serialize(request, RequestJson), Encoding.UTF8, "application/json")
            };

            message.Headers.Authorization = new AuthenticationHeaderValue("Bearer", tokens.ForServer(room, DateTimeOffset.UtcNow));

            using var response = await client.SendAsync(message, cancellationToken);

            // A wrong api_url answers 404 too, with Twirp's bad_route.
            if (response.StatusCode == HttpStatusCode.NotFound &&
                LiveKitJson.Read<TwirpError>(await response.Content.ReadAsStringAsync(cancellationToken))?.Code == "not_found")
            {
                return Outcome<T>.Fail(ParticipantNotFound);
            }

            if (!response.IsSuccessStatusCode)
            {
                logger.LogWarning("LiveKit {Method} answered {Status}; check the voice api_url, API key and secret", method, (int)response.StatusCode);
                return Outcome<T>.Fail(Unavailable);
            }

            var value = LiveKitJson.Read<T>(await response.Content.ReadAsStringAsync(cancellationToken));

            return value is null ? Outcome<T>.Fail(Unavailable) : Outcome<T>.Success(value);
        }
        catch (Exception error) when (error is HttpRequestException or JsonException or TaskCanceledException && !cancellationToken.IsCancellationRequested)
        {
            logger.LogWarning("LiveKit {Method} failed ({Type}); check that the voice server is reachable at the configured api_url", method, error.GetType().Name);
            return Outcome<T>.Fail(Unavailable);
        }
    }
}
