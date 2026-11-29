// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Guild.Services.Core;
using Binguschat.Guild.Services.Voice;

namespace Binguschat.Guild.Services.Domain;

/// <summary>Applies LiveKit's webhooks to the voice state. Rooms that are not this guild's voice channels are ignored.</summary>
public sealed class VoiceWebhookService(
    GuildIdentity identity,
    VoiceAdmission admission,
    VoiceStates states,
    LiveKitRooms rooms,
    VoiceEnforcement enforcement,
    ILogger<VoiceWebhookService> logger)
{
    public async Task HandleAsync(LiveKitWebhook webhook, CancellationToken cancellationToken)
    {
        if (VoiceRooms.ChannelOf(identity.GuildId, webhook.Room?.Name) is not { } channelId)
        {
            return;
        }

        switch (webhook.Event)
        {
            case LiveKitEvents.ParticipantJoined when webhook.Participant is { } participant:
                await JoinedAsync(channelId, participant, cancellationToken);
                break;

            case LiveKitEvents.ParticipantLeft or LiveKitEvents.ParticipantConnectionAborted when webhook.Participant is { } participant:
                if (Guid.TryParse(participant.Identity, out var memberId))
                {
                    states.Left(memberId, channelId, participant.Sid);
                }

                break;

            case LiveKitEvents.TrackPublished or LiveKitEvents.TrackUnpublished when webhook.Participant is { } participant && webhook.Track is { } track:
                TrackChanged(channelId, participant, track, webhook.Event == LiveKitEvents.TrackPublished);
                break;

            case LiveKitEvents.RoomFinished:
                states.RemoveChannel(channelId);
                break;
        }
    }

    private async Task JoinedAsync(Guid channelId, LiveKitParticipant participant, CancellationToken cancellationToken)
    {
        if (await admission.AdmitAsync(channelId, participant, cancellationToken) is not { } admitted)
        {
            return;
        }

        // A join that arrives after the member moved on to another room is stale; acting on it would pull them out of
        // the room they are in.
        if (states.Get(admitted.MemberId) is { } current && current.ChannelId != channelId &&
            !await StillInAsync(channelId, participant.Sid, cancellationToken))
        {
            return;
        }

        var previous = states.Joined(admitted, channelId);

        // The token may predate a mute or a lost permission.
        enforcement.Recheck([admitted.MemberId]);

        if (previous is null)
        {
            return;
        }

        var removal = await rooms.RemoveParticipantAsync(VoiceRooms.Name(identity.GuildId, previous.Value), participant.Identity, cancellationToken);

        if (removal.Failure is { } failure && failure != LiveKitRooms.ParticipantNotFound)
        {
            logger.LogWarning("Could not disconnect a member from their previous voice channel; it is corrected at the next voice check");
        }
    }

    // When LiveKit can't be asked, the join is taken as current.
    private async Task<bool> StillInAsync(Guid channelId, string sid, CancellationToken cancellationToken)
    {
        var present = await rooms.ListParticipantsAsync(VoiceRooms.Name(identity.GuildId, channelId), cancellationToken);
        return present.Failure is not null || present.Value!.Any(item => item.Sid == sid);
    }

    private void TrackChanged(Guid channelId, LiveKitParticipant participant, LiveKitTrack track, bool published)
    {
        if (!Guid.TryParse(participant.Identity, out var memberId))
        {
            return;
        }

        if (string.Equals(track.Source, LiveKitSources.Camera, StringComparison.OrdinalIgnoreCase))
        {
            states.SetTrack(memberId, channelId, participant.Sid, camera: true, published);
        }
        else if (string.Equals(track.Source, LiveKitSources.ScreenShare, StringComparison.OrdinalIgnoreCase))
        {
            states.SetTrack(memberId, channelId, participant.Sid, camera: false, published);
        }
    }
}
