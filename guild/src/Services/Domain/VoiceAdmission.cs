// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Guild.Services.Core;
using Binguschat.Guild.Services.Voice;

namespace Binguschat.Guild.Services.Domain;

/// <summary>Decides whether a participant in a voice room belongs there, disconnecting those who do not.</summary>
public sealed class VoiceAdmission(
    GuildAdministration administration,
    ChannelAccess access,
    GuildIdentity identity,
    LiveKitRooms rooms,
    ILogger<VoiceAdmission> logger)
{
    /// <summary>
    /// The participant as voice state when they are a current member who may connect to the channel;
    /// otherwise they are removed from the room and the result is null.
    /// </summary>
    public async Task<VoiceParticipant?> AdmitAsync(Guid channelId, LiveKitParticipant participant, CancellationToken cancellationToken)
    {
        var admitted = VoiceParticipant.From(participant);

        if (admitted is not null && await MayConnectAsync(admitted.MemberId, channelId, cancellationToken))
        {
            return admitted;
        }

        var removal = await rooms.RemoveParticipantAsync(VoiceRooms.Name(identity.GuildId, channelId), participant.Identity, cancellationToken);

        if (removal.Failure is { } failure && failure != LiveKitRooms.ParticipantNotFound)
        {
            logger.LogWarning("Could not disconnect a participant who may not connect; it is retried at the next voice check");
        }

        return null;
    }

    private async Task<bool> MayConnectAsync(Guid memberId, Guid channelId, CancellationToken cancellationToken)
    {
        if (await administration.LoadActorAsync(memberId, cancellationToken) is not { } actor)
        {
            return false;
        }

        return await access.InChannelAsync(actor, channelId, cancellationToken) is { ViewChannel: true, Connect: true };
    }
}
