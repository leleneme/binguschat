// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Guild.Http;
using Binguschat.Guild.Models;
using Binguschat.Guild.Services.Core;

namespace Binguschat.Guild.Services.Voice;

/// <summary>
/// Changes what a connected participant may do in LiveKit and keeps the voice state in step with the result.
/// A participant LiveKit does not know is no longer in the channel, so their state is dropped.
/// </summary>
public sealed class VoiceControl(GuildIdentity identity, LiveKitRooms rooms, VoiceStates states)
{
    public async Task<Outcome<bool>> DisconnectAsync(Guid memberId, Guid channelId, CancellationToken cancellationToken)
    {
        var result = await rooms.RemoveParticipantAsync(Room(channelId), memberId.ToString(), cancellationToken);

        if (result.Failure is { } failure && failure != LiveKitRooms.ParticipantNotFound)
        {
            return Outcome<bool>.Fail(failure);
        }

        states.Left(memberId, channelId);
        return Outcome<bool>.Success(true);
    }

    /// <summary>
    /// Applies the member's current permissions to the participant; LiveKit unpublishes what they no longer
    /// allow. With <paramref name="muteMicrophone"/>, their published microphone is muted as well.
    /// </summary>
    public async Task<Outcome<bool>> ApplyAsync(
        Guid memberId, Guid channelId, ChannelPermissions permissions, bool serverMuted, bool muteMicrophone, CancellationToken cancellationToken)
    {
        string room = Room(channelId);
        string participant = memberId.ToString();

        if (muteMicrophone && await MuteMicrophoneAsync(room, participant, cancellationToken) is { } muting && muting != LiveKitRooms.ParticipantNotFound)
        {
            return Outcome<bool>.Fail(muting);
        }

        var result = await rooms.UpdatePermissionAsync(room, participant, VoiceGrants.ForParticipant(permissions, serverMuted), cancellationToken);

        if (result.Failure is { } failure)
        {
            if (failure == LiveKitRooms.ParticipantNotFound)
            {
                states.Left(memberId, channelId);
            }

            return Outcome<bool>.Fail(failure);
        }

        return Outcome<bool>.Success(true);
    }

    private async Task<ApiFailure?> MuteMicrophoneAsync(string room, string participant, CancellationToken cancellationToken)
    {
        var present = await rooms.ListParticipantsAsync(room, cancellationToken);

        if (present.Failure is { } failure)
        {
            return failure;
        }

        var microphones = present.Value!.FirstOrDefault(item => item.Identity == participant)?.Tracks?
            .Where(track => string.Equals(track.Source, LiveKitSources.Microphone, StringComparison.OrdinalIgnoreCase)) ?? [];

        foreach (var track in microphones)
        {
            var muted = await rooms.MuteTrackAsync(room, participant, track.Sid, true, cancellationToken);

            if (muted.Failure is { } error && error != LiveKitRooms.ParticipantNotFound)
            {
                return error;
            }
        }

        return null;
    }

    private string Room(Guid channelId) => VoiceRooms.Name(identity.GuildId, channelId);
}
