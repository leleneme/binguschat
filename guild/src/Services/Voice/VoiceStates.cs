// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Guild.Services.Events;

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
public sealed class VoiceStates(VoiceBroadcaster broadcaster)
{
    private readonly Lock gate = new();
    private readonly Dictionary<Guid, VoiceState> byMember = [];

    // Counts every change, and when each member's state last changed, so a rebuild from an older listing
    // leaves alone what happened after it.
    private long revision;
    private readonly Dictionary<Guid, long> changedAt = [];

    /// <summary>Marks a point in time for <see cref="Replace"/>.</summary>
    public long Revision
    {
        get
        {
            lock (gate)
            {
                return revision;
            }
        }
    }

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
                Store(current, current with { Sid = participant.Sid, Camera = participant.Camera, Screen = participant.Screen });
                return null;
            }

            Store(current, new VoiceState(participant.MemberId, channelId, participant.Sid, false, false, false, participant.Camera, participant.Screen));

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

            Remove(current);
            return true;
        }
    }

    /// <summary>Records a track of the participant <paramref name="sid"/>; one that was replaced since changes nothing.</summary>
    public void SetTrack(Guid memberId, Guid channelId, string? sid, bool camera, bool published)
    {
        lock (gate)
        {
            var current = byMember.GetValueOrDefault(memberId);

            if (current is not null && current.ChannelId == channelId && (current.Sid is null || current.Sid == sid))
            {
                Store(current, camera ? current with { Camera = published } : current with { Screen = published });
            }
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
                Remove(state);
            }

            return removed;
        }
    }

    /// <summary>
    /// Makes the channel hold exactly these participants, listed after <paramref name="listedAfter"/>, keeping what
    /// members set for themselves. Members whose state changed since are left as they are.
    /// </summary>
    public void Replace(Guid channelId, IReadOnlyList<VoiceParticipant> participants, long listedAfter)
    {
        lock (gate)
        {
            var present = participants.Select(participant => participant.MemberId).ToHashSet();
            bool Unchanged(Guid memberId) => changedAt.GetValueOrDefault(memberId) <= listedAfter;

            foreach (var state in byMember.Values.Where(state => state.ChannelId == channelId && !present.Contains(state.MemberId) && Unchanged(state.MemberId)).ToList())
            {
                Remove(state);
            }

            foreach (var participant in participants.Where(participant => Unchanged(participant.MemberId)))
            {
                var current = byMember.GetValueOrDefault(participant.MemberId);

                Store(current, current?.ChannelId == channelId
                    ? current with { Sid = participant.Sid, Camera = participant.Camera, Screen = participant.Screen }
                    : new VoiceState(participant.MemberId, channelId, participant.Sid, false, false, false, participant.Camera, participant.Screen));
            }
        }
    }

    /// <summary>Sets what the member reports about themselves; null if they are not in a voice channel.</summary>
    public VoiceState? SetSelf(Guid memberId, bool selfMute, bool selfDeaf)
    {
        lock (gate)
        {
            if (byMember.GetValueOrDefault(memberId) is not { } current)
            {
                return null;
            }

            var next = current with { SelfMute = selfMute, SelfDeaf = selfDeaf };
            Store(current, next);

            return next;
        }
    }

    /// <summary>Sets the moderator's mute; null if the member is not in that channel.</summary>
    public VoiceState? SetServerMute(Guid memberId, Guid channelId, bool serverMute)
    {
        lock (gate)
        {
            if (byMember.GetValueOrDefault(memberId) is not { } current || current.ChannelId != channelId)
            {
                return null;
            }

            var next = current with { ServerMute = serverMute };
            Store(current, next);

            return next;
        }
    }

    // Stores the next state and tells viewers of the channel what changed. Callers hold the lock.
    private void Store(VoiceState? previous, VoiceState next)
    {
        byMember[next.MemberId] = next;
        changedAt[next.MemberId] = ++revision;

        if (previous is not null && previous.ChannelId != next.ChannelId)
        {
            broadcaster.Publish(new VoiceChange(EventFrames.Voice.Left(previous), previous.ChannelId));
        }

        if (previous is null || previous.ChannelId != next.ChannelId || previous with { Sid = next.Sid } != next)
        {
            broadcaster.Publish(new VoiceChange(EventFrames.Voice.Of(next), next.ChannelId));
        }
    }

    private void Remove(VoiceState previous)
    {
        byMember.Remove(previous.MemberId);
        changedAt[previous.MemberId] = ++revision;
        broadcaster.Publish(new VoiceChange(EventFrames.Voice.Left(previous), previous.ChannelId));
    }
}
