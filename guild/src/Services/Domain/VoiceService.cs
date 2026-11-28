// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Guild.Configuration;
using Binguschat.Guild.Database;
using Binguschat.Guild.Http;
using Binguschat.Guild.Models;
using Binguschat.Guild.Models.Responses;
using Binguschat.Guild.Services.Core;
using Binguschat.Guild.Services.Voice;
using Microsoft.EntityFrameworkCore;

namespace Binguschat.Guild.Services.Domain;

/// <summary>Voice channels: who may join, and the credentials to join the channel's room.</summary>
public sealed class VoiceService(
    GuildDbContext db,
    GuildAdministration administration,
    ChannelAccess access,
    GuildIdentity identity,
    AppConfig config,
    LiveKitRooms rooms,
    LiveKitTokens tokens,
    VoiceStates states)
{
    public static readonly ApiFailure Full = new(409, "voice_channel_full", "The voice channel is full");
    public static readonly ApiFailure NotInVoice = new(409, "not_in_voice", "You are not in a voice channel");

    /// <summary>
    /// A token for the channel's room, granting only what the member's permissions in the channel allow.
    /// A member already in the room may always get another, so rejoining from another device works when it is full.
    /// </summary>
    public async Task<Outcome<VoiceJoinResponse>> JoinAsync(Guid memberId, Guid channelId, CancellationToken cancellationToken)
    {
        if (!config.Voice.Enabled)
        {
            return Outcome<VoiceJoinResponse>.Fail(ChannelService.VoiceUnavailable);
        }

        if (await administration.LoadActorAsync(memberId, cancellationToken) is not { } actor)
        {
            return Outcome<VoiceJoinResponse>.Fail(GuildSessionService.InvalidSession);
        }

        bool voice = await db.Channels.AnyAsync(channel =>
            channel.Id == channelId && channel.Type == ChannelTypes.Voice && channel.DeletedAt == null, cancellationToken);

        var permissions = voice ? await access.InChannelAsync(actor, channelId, cancellationToken) : null;

        if (permissions is not { ViewChannel: true })
        {
            return Outcome<VoiceJoinResponse>.Fail(ChannelService.NotFound);
        }

        if (!permissions.Connect)
        {
            return Outcome<VoiceJoinResponse>.Fail(GuildAdministration.MissingPermission);
        }

        string room = VoiceRooms.Name(identity.GuildId, channelId);
        string participant = memberId.ToString();
        var present = await rooms.ListParticipantsAsync(room, cancellationToken);

        if (present.Failure is { } failure)
        {
            return Outcome<VoiceJoinResponse>.Fail(failure);
        }

        if (present.Value!.Count >= VoiceLimits.MaxParticipants && present.Value.All(item => item.Identity != participant))
        {
            return Outcome<VoiceJoinResponse>.Fail(Full);
        }

        var name = await db.Members.Where(member => member.Id == memberId)
            .Select(member => member.DisplayName ?? member.Username).SingleAsync(cancellationToken);

        var token = tokens.ForParticipant(participant, name ?? participant, Grant(room, permissions), DateTimeOffset.UtcNow);
        return Outcome<VoiceJoinResponse>.Success(new VoiceJoinResponse(config.Voice.Url, token.Token, token.ExpiresAt));
    }

    /// <summary>The voice states of the channels the member can view.</summary>
    public async Task<Outcome<IReadOnlyList<VoiceStateResponse>>> ListAsync(Guid memberId, CancellationToken cancellationToken)
    {
        if (await administration.LoadActorAsync(memberId, cancellationToken) is null)
        {
            return Outcome<IReadOnlyList<VoiceStateResponse>>.Fail(GuildSessionService.InvalidSession);
        }

        var all = states.All();

        if (all.Count == 0)
        {
            return Outcome<IReadOnlyList<VoiceStateResponse>>.Success([]);
        }

        var permissions = await access.ForMemberAsync(memberId, cancellationToken);

        return Outcome<IReadOnlyList<VoiceStateResponse>>.Success(all
            .Where(state => permissions.TryGetValue(state.ChannelId, out var channel) && channel.ViewChannel)
            .OrderBy(state => state.ChannelId).ThenBy(state => state.MemberId)
            .Select(VoiceStateResponse.Of)
            .ToList());
    }

    /// <summary>Sets the mute and deafen others see for the member's current voice channel.</summary>
    public Outcome<VoiceStateResponse> SetSelf(Guid memberId, bool selfMute, bool selfDeaf) =>
        states.SetSelf(memberId, selfMute, selfDeaf) is { } state
            ? Outcome<VoiceStateResponse>.Success(VoiceStateResponse.Of(state))
            : Outcome<VoiceStateResponse>.Fail(NotInVoice);

    private static VideoGrant Grant(string room, ChannelPermissions permissions)
    {
        var sources = new List<string>();

        if (permissions.Speak)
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
}
