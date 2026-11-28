// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

namespace Binguschat.Guild.Services.Voice;

/// <summary>A member in a voice channel. <c>Sid</c> is the LiveKit participant, so a stale disconnect is recognized.</summary>
public sealed record VoiceState(
    Guid MemberId,
    Guid ChannelId,
    string? Sid,
    bool SelfMute,
    bool SelfDeaf,
    bool ServerMute,
    bool Camera,
    bool Screen);

/// <summary>A participant as LiveKit reports it, to be merged into <see cref="VoiceStates"/>.</summary>
public sealed record VoiceParticipant(Guid MemberId, string? Sid, bool Camera, bool Screen)
{
    public static VoiceParticipant? From(LiveKitParticipant participant) =>
        Guid.TryParse(participant.Identity, out var memberId)
            ? new VoiceParticipant(memberId, participant.Sid, Publishes(participant, LiveKitSources.Camera), Publishes(participant, LiveKitSources.ScreenShare))
            : null;

    public static bool Publishes(LiveKitParticipant participant, string source) =>
        participant.Tracks?.Any(track => string.Equals(track.Source, source, StringComparison.OrdinalIgnoreCase)) == true;
}

/// <summary>
/// Who is in which voice channel, in memory. A member is in at most one channel; joining another replaces
/// the state, which also clears the server mute. Every method is idempotent.
/// </summary>
public sealed class VoiceStates
{
    private readonly Lock gate = new();
    private readonly Dictionary<Guid, VoiceState> byMember = [];

    public VoiceState? Get(Guid memberId)
    {
        lock (gate)
        {
            return byMember.GetValueOrDefault(memberId);
        }
    }

    public IReadOnlyList<VoiceState> All()
    {
        lock (gate)
        {
            return byMember.Values.ToList();
        }
    }

    public IReadOnlyList<VoiceState> InChannel(Guid channelId)
    {
        lock (gate)
        {
            return byMember.Values.Where(state => state.ChannelId == channelId).ToList();
        }
    }

    /// <summary>
    /// Records a member joining a channel. Returns the channel they were in before when it differs, so the
    /// caller can disconnect them from it.
    /// </summary>
    public Guid? Joined(VoiceParticipant participant, Guid channelId)
    {
        lock (gate)
        {
            var current = byMember.GetValueOrDefault(participant.MemberId);

            if (current?.ChannelId == channelId)
            {
                byMember[participant.MemberId] = current with { Sid = participant.Sid, Camera = participant.Camera, Screen = participant.Screen };
                return null;
            }

            byMember[participant.MemberId] = new VoiceState(
                participant.MemberId, channelId, participant.Sid, false, false, false, participant.Camera, participant.Screen);

            return current?.ChannelId;
        }
    }

    /// <summary>Removes the member from the channel. With a <paramref name="sid"/>, only if it is the participant on record.</summary>
    public bool Left(Guid memberId, Guid channelId, string? sid = null)
    {
        lock (gate)
        {
            var current = byMember.GetValueOrDefault(memberId);

            if (current is null || current.ChannelId != channelId || (sid is not null && current.Sid is not null && current.Sid != sid))
            {
                return false;
            }

            return byMember.Remove(memberId);
        }
    }

    public bool SetTrack(Guid memberId, Guid channelId, bool camera, bool published)
    {
        lock (gate)
        {
            var current = byMember.GetValueOrDefault(memberId);

            if (current is null || current.ChannelId != channelId)
            {
                return false;
            }

            var next = camera ? current with { Camera = published } : current with { Screen = published };
            byMember[memberId] = next;

            return next != current;
        }
    }

    /// <summary>Drops everyone in the channel, as when its room closes.</summary>
    public IReadOnlyList<VoiceState> RemoveChannel(Guid channelId)
    {
        lock (gate)
        {
            var removed = byMember.Values.Where(state => state.ChannelId == channelId).ToList();

            foreach (var state in removed)
            {
                byMember.Remove(state.MemberId);
            }

            return removed;
        }
    }

    /// <summary>Makes the channel hold exactly these participants, keeping what members set for themselves.</summary>
    public void Replace(Guid channelId, IReadOnlyList<VoiceParticipant> participants)
    {
        lock (gate)
        {
            var present = participants.Select(participant => participant.MemberId).ToHashSet();

            foreach (var state in byMember.Values.Where(state => state.ChannelId == channelId && !present.Contains(state.MemberId)).ToList())
            {
                byMember.Remove(state.MemberId);
            }

            foreach (var participant in participants)
            {
                var current = byMember.GetValueOrDefault(participant.MemberId);

                byMember[participant.MemberId] = current?.ChannelId == channelId
                    ? current with { Sid = participant.Sid, Camera = participant.Camera, Screen = participant.Screen }
                    : new VoiceState(participant.MemberId, channelId, participant.Sid, false, false, false, participant.Camera, participant.Screen);
            }
        }
    }
}
