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
    VoiceStates states,
    VoiceControl control)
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

        // The check above can't stop members who fetch tokens at the same time; LiveKit refuses those past the cap.
        if (present.Value.Count == 0 && (await rooms.CreateRoomAsync(room, VoiceLimits.MaxParticipants, cancellationToken)).Failure is { } unopened)
        {
            return Outcome<VoiceJoinResponse>.Fail(unopened);
        }

        var name = await db.Members.Where(member => member.Id == memberId)
            .Select(member => member.DisplayName ?? member.Username).SingleAsync(cancellationToken);

        bool serverMuted = states.Get(memberId) is { ServerMute: true } current && current.ChannelId == channelId;
        var token = tokens.ForParticipant(participant, name ?? participant, VoiceGrants.ForToken(room, permissions, serverMuted), DateTimeOffset.UtcNow);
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

    /// <summary>
    /// Server-mutes or unmutes a member in the channel. Needs moderate_voice and a higher rank than the target,
    /// who must be in the channel. The change and its audit entry commit before LiveKit is told.
    /// </summary>
    public async Task<Outcome<VoiceStateResponse>> SetServerMuteAsync(
        Guid actorId, Guid channelId, Guid targetId, bool serverMute, CancellationToken cancellationToken)
    {
        var authorized = await ModerateAsync(actorId, channelId, targetId, serverMute ? "voice.mute" : "voice.unmute",
            changes: state => state.ServerMute != serverMute, cancellationToken);

        if (authorized.Failure is { } failure)
        {
            return Outcome<VoiceStateResponse>.Fail(failure);
        }

        if (states.SetServerMute(targetId, channelId, serverMute) is not { } state)
        {
            return Outcome<VoiceStateResponse>.Fail(LiveKitRooms.ParticipantNotFound);
        }

        var applied = await control.ApplyAsync(targetId, channelId, authorized.Value!, serverMute, muteMicrophone: serverMute, cancellationToken);

        return applied.Failure is { } error ? Outcome<VoiceStateResponse>.Fail(error) : Outcome<VoiceStateResponse>.Success(VoiceStateResponse.Of(state));
    }

    /// <summary>Disconnects a member from the channel, under the same rules as <see cref="SetServerMuteAsync"/>.</summary>
    public async Task<Outcome<bool>> DisconnectAsync(Guid actorId, Guid channelId, Guid targetId, CancellationToken cancellationToken)
    {
        var authorized = await ModerateAsync(actorId, channelId, targetId, "voice.disconnect", changes: _ => true, cancellationToken);

        return authorized.Failure is { } failure
            ? Outcome<bool>.Fail(failure)
            : await control.DisconnectAsync(targetId, channelId, cancellationToken);
    }

    // Checks the rules and records the audit entry in one transaction. Returns the target's permissions in the channel.
    private Task<Outcome<ChannelPermissions>> ModerateAsync(
        Guid actorId, Guid channelId, Guid targetId, string action, Func<VoiceState, bool> changes, CancellationToken cancellationToken)
    {
        if (!config.Voice.Enabled)
        {
            return Task.FromResult(Outcome<ChannelPermissions>.Fail(ChannelService.VoiceUnavailable));
        }

        return administration.RunAsync<ChannelPermissions>(actorId, async (actor, now) =>
        {
            var viewable = await access.InChannelAsync(actor, channelId, cancellationToken);

            bool voice = viewable is { ViewChannel: true } && await db.Channels.AnyAsync(channel =>
                channel.Id == channelId && channel.Type == ChannelTypes.Voice && channel.DeletedAt == null, cancellationToken);

            if (!voice)
            {
                return Outcome<ChannelPermissions>.Fail(ChannelService.NotFound);
            }

            if (!actor.Permissions.ModerateVoice)
            {
                return Outcome<ChannelPermissions>.Fail(GuildAdministration.MissingPermission);
            }

            if (states.Get(targetId) is not { } state || state.ChannelId != channelId)
            {
                return Outcome<ChannelPermissions>.Fail(LiveKitRooms.ParticipantNotFound);
            }

            if (!actor.Rank.Outranks(await administration.RankOfAsync(targetId, cancellationToken)))
            {
                return Outcome<ChannelPermissions>.Fail(GuildAdministration.InsufficientRank);
            }

            if (changes(state))
            {
                administration.Audit(actor.MemberId, action, now, targetMemberId: targetId, targetChannelId: channelId);
            }

            var target = await access.ForMemberAsync(targetId, cancellationToken, channelId);

            return target.TryGetValue(channelId, out var permissions)
                ? Outcome<ChannelPermissions>.Success(permissions)
                : Outcome<ChannelPermissions>.Fail(LiveKitRooms.ParticipantNotFound);
        }, cancellationToken);
    }
}
