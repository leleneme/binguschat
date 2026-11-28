// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Guild.Configuration;
using Binguschat.Guild.Database;
using Binguschat.Guild.Database.Models;
using Binguschat.Guild.Http;
using Binguschat.Guild.Models;
using Binguschat.Guild.Models.Requests;
using Binguschat.Guild.Models.Responses;
using Binguschat.Guild.Services.Events;
using Microsoft.EntityFrameworkCore;

namespace Binguschat.Guild.Services.Domain;

/// <summary>Text and voice channels and their per-role overrides. Positions are dense, starting at 0.</summary>
public sealed class ChannelService(GuildDbContext db, GuildAdministration administration, ChannelAccess access, EventLog events, AppConfig config)
{
    public const int MaxChannels = 500;

    // Hidden and missing channels look the same, so channel IDs reveal nothing to members who cannot see them.
    public static readonly ApiFailure NotFound = new(404, "channel_not_found", "Channel not found");
    public static readonly ApiFailure TooMany = new(409, "too_many_channels", "The guild has the maximum number of channels");
    public static readonly ApiFailure NotATextChannel = new(422, "not_a_text_channel", "Voice channels have no messages");
    public static readonly ApiFailure VoiceUnavailable = new(501, "voice_unavailable", "This guild does not offer voice");

    public async Task<Outcome<IReadOnlyList<ChannelResponse>>> ListAsync(Guid memberId, CancellationToken cancellationToken)
    {
        if (await administration.LoadActorAsync(memberId, cancellationToken) is not { } actor)
        {
            return Outcome<IReadOnlyList<ChannelResponse>>.Fail(GuildSessionService.InvalidSession);
        }

        var permissions = await access.ForMemberAsync(actor.MemberId, cancellationToken);
        var visible = permissions.Where(item => item.Value.ViewChannel).Select(item => item.Key).ToList();

        var channels = await db.Channels.Where(channel => visible.Contains(channel.Id))
            .OrderBy(channel => channel.Position).ThenBy(channel => channel.Id)
            .ToListAsync(cancellationToken);

        var overrides = actor.Permissions.ManageChannels
            ? (await db.ChannelRoleOverrides.Where(item => visible.Contains(item.ChannelId)).ToListAsync(cancellationToken))
                .ToLookup(item => item.ChannelId)
            : null;

        return Outcome<IReadOnlyList<ChannelResponse>>.Success(channels
            .Select(channel => Describe(channel, permissions[channel.Id], overrides?[channel.Id]))
            .ToList());
    }

    public Task<Outcome<ChannelResponse>> CreateAsync(Guid actorId, CreateChannelRequest request, CancellationToken cancellationToken) =>
        administration.RunAsync<ChannelResponse>(actorId, async (actor, now) =>
        {
            if (!actor.Permissions.ManageChannels)
            {
                return Outcome<ChannelResponse>.Fail(GuildAdministration.MissingPermission);
            }

            var added = await AddAsync(actor.MemberId, "channel.create", request, now, cancellationToken);

            if (added.Failure is { } failure)
            {
                return Outcome<ChannelResponse>.Fail(failure);
            }

            var channel = added.Value!;
            var permissions = await PermissionsAfterSaveAsync(actor, channel.Id, cancellationToken);
            return Outcome<ChannelResponse>.Success(WithOverrides(channel, permissions, []));
        }, cancellationToken);

    public Task<Outcome<OperatorChannelResponse>> CreateAsOperatorAsync(CreateChannelRequest request, CancellationToken cancellationToken) =>
        events.RunAsync(async now =>
        {
            var added = await AddAsync(null, "ctl.channel.create", request, now, cancellationToken);

            if (added.Failure is { } failure)
            {
                return Outcome<OperatorChannelResponse>.Fail(failure);
            }

            var channel = added.Value!;

            return Outcome<OperatorChannelResponse>.Success(
                new OperatorChannelResponse(channel.Id, channel.Name, channel.Topic, channel.Type, channel.Position, channel.SlowmodeSeconds));
        }, cancellationToken);

    private async Task<Outcome<Channel>> AddAsync(
        Guid? actorId, string action, CreateChannelRequest request, DateTimeOffset now, CancellationToken cancellationToken)
    {
        string type = request.Type ?? ChannelTypes.Text;

        if (type == ChannelTypes.Voice && !config.Voice.Enabled)
        {
            return Outcome<Channel>.Fail(VoiceUnavailable);
        }

        var live = await LiveChannelsAsync(cancellationToken);

        if (live.Count >= MaxChannels)
        {
            return Outcome<Channel>.Fail(TooMany);
        }

        var channel = new Channel
        {
            Name = request.Name!,
            Topic = string.IsNullOrEmpty(request.Topic) ? null : request.Topic,
            Type = type,
            Position = live.Count,
            SlowmodeSeconds = request.SlowmodeSeconds ?? 0,
            CreatedAt = now
        };

        db.Channels.Add(channel);
        administration.Audit(actorId, action, now, targetChannelId: channel.Id);
        await administration.EmitAsync(EventTypes.ChannelCreated, now, cancellationToken, channelId: channel.Id, resourceId: channel.Id);
        return Outcome<Channel>.Success(channel);
    }

    public Task<Outcome<ChannelResponse>> UpdateAsync(
        Guid actorId, Guid channelId, UpdateChannelRequest request, CancellationToken cancellationToken) =>
        administration.RunAsync<ChannelResponse>(actorId, async (actor, now) =>
        {
            var (channel, permissions, failure) = await ManagedChannelAsync(actor, channelId, cancellationToken);

            if (failure is not null)
            {
                return Outcome<ChannelResponse>.Fail(failure);
            }

            channel!.Name = request.Name ?? channel.Name;
            channel.Topic = request.Topic is null ? channel.Topic : request.Topic.Length == 0 ? null : request.Topic;
            channel.SlowmodeSeconds = request.SlowmodeSeconds ?? channel.SlowmodeSeconds;

            await db.Channels.Where(item => item.Id == channel.Id).ExecuteUpdateAsync(setters => setters
                .SetProperty(item => item.Name, channel.Name)
                .SetProperty(item => item.Topic, channel.Topic)
                .SetProperty(item => item.SlowmodeSeconds, channel.SlowmodeSeconds)
                .SetProperty(item => item.Version, Guid.NewGuid()), cancellationToken);

            if (request.Position is { } position && position != channel.Position)
            {
                var live = await LiveChannelsAsync(cancellationToken);
                live.RemoveAll(item => item.Id == channel.Id);
                live.Insert(Math.Min(position, live.Count), channel);
                await RenumberAsync(live, cancellationToken);
            }

            administration.Audit(actor.MemberId, "channel.update", now, targetChannelId: channel.Id);
            await administration.EmitAsync(EventTypes.ChannelUpdated, now, cancellationToken, channelId: channel.Id, resourceId: channel.Id);

            return Outcome<ChannelResponse>.Success(WithOverrides(channel, permissions!, await OverridesAsync(channel.Id, cancellationToken)));
        }, cancellationToken);

    /// <summary>Hides the channel. Its messages stay stored until an explicit purge.</summary>
    public Task<Outcome<bool>> DeleteAsync(Guid actorId, Guid channelId, CancellationToken cancellationToken) =>
        administration.RunAsync<bool>(actorId, async (actor, now) =>
        {
            var (_, _, failure) = await ManagedChannelAsync(actor, channelId, cancellationToken);

            if (failure is not null)
            {
                return Outcome<bool>.Fail(failure);
            }

            await db.Channels.Where(item => item.Id == channelId)
                .ExecuteUpdateAsync(setters => setters.SetProperty(item => item.DeletedAt, now), cancellationToken);
            await RenumberAsync(await LiveChannelsAsync(cancellationToken), cancellationToken);

            administration.Audit(actor.MemberId, "channel.delete", now, targetChannelId: channelId);
            await administration.EmitAsync(EventTypes.ChannelDeleted, now, cancellationToken, channelId: channelId, resourceId: channelId);

            return Outcome<bool>.Success(true);
        }, cancellationToken);

    /// <summary>
    /// Replaces a role's override in a channel. The role must be below the actor's highest role, and a value
    /// can only become true where the actor has that permission in this channel.
    /// </summary>
    public Task<Outcome<IReadOnlyList<ChannelOverrideResponse>>> SetOverrideAsync(
        Guid actorId, Guid channelId, Guid roleId, ChannelOverrideRequest request, CancellationToken cancellationToken) =>
        administration.RunAsync<IReadOnlyList<ChannelOverrideResponse>>(actorId, async (actor, now) =>
        {
            var (_, permissions, failure) = await ManagedChannelAsync(actor, channelId, cancellationToken);

            if (failure is not null)
            {
                return Outcome<IReadOnlyList<ChannelOverrideResponse>>.Fail(failure);
            }

            var role = await db.Roles.SingleOrDefaultAsync(item => item.Id == roleId, cancellationToken);

            if (role is null)
            {
                return Outcome<IReadOnlyList<ChannelOverrideResponse>>.Fail(RoleService.NotFound);
            }

            if (!actor.Rank.CanManageRole(role.Position))
            {
                return Outcome<IReadOnlyList<ChannelOverrideResponse>>.Fail(GuildAdministration.InsufficientRank);
            }

            var current = await db.ChannelRoleOverrides.SingleOrDefaultAsync(
                item => item.ChannelId == channelId && item.RoleId == roleId, cancellationToken);

            if (!CanGrant(permissions!, current, request))
            {
                return Outcome<IReadOnlyList<ChannelOverrideResponse>>.Fail(GuildAdministration.CannotGrant);
            }

            await db.ChannelRoleOverrides.Where(item => item.ChannelId == channelId && item.RoleId == roleId)
                .ExecuteDeleteAsync(cancellationToken);

            // An override with nothing set means "inherit everything", which is the same as no row.
            if (request is not { ViewChannel: null, ReadHistory: null, SendMessages: null, ManageMessages: null,
                Connect: null, Speak: null, Video: null, Stream: null })
            {
                db.ChannelRoleOverrides.Add(new ChannelRoleOverride
                {
                    ChannelId = channelId,
                    RoleId = roleId,
                    ViewChannel = request.ViewChannel,
                    ReadHistory = request.ReadHistory,
                    SendMessages = request.SendMessages,
                    ManageMessages = request.ManageMessages,
                    Connect = request.Connect,
                    Speak = request.Speak,
                    Video = request.Video,
                    Stream = request.Stream
                });
            }

            administration.Audit(actor.MemberId, "channel.override", now, targetRoleId: roleId, targetChannelId: channelId);
            await administration.EmitAsync(EventTypes.ChannelPermissionsUpdated, now, cancellationToken, channelId: channelId, resourceId: channelId);

            await db.SaveChangesAsync(cancellationToken);
            return Outcome<IReadOnlyList<ChannelOverrideResponse>>.Success(await OverridesAsync(channelId, cancellationToken));
        }, cancellationToken);

    public Task<Outcome<IReadOnlyList<ChannelOverrideResponse>>> ClearOverrideAsync(
        Guid actorId, Guid channelId, Guid roleId, CancellationToken cancellationToken) =>
        SetOverrideAsync(actorId, channelId, roleId, new ChannelOverrideRequest(null, null, null, null), cancellationToken);

    // A channel the actor can see and manage: needs manage_channels and view access to that channel.
    private async Task<(Channel? Channel, ChannelPermissions? Permissions, ApiFailure? Failure)> ManagedChannelAsync(
        Actor actor, Guid channelId, CancellationToken cancellationToken)
    {
        var channel = await db.Channels.SingleOrDefaultAsync(item => item.Id == channelId && item.DeletedAt == null, cancellationToken);
        var permissions = channel is null ? null : await access.InChannelAsync(actor, channelId, cancellationToken);

        if (channel is null || permissions is not { ViewChannel: true })
        {
            return (null, null, NotFound);
        }

        return actor.Permissions.ManageChannels ? (channel, permissions, null) : (null, null, GuildAdministration.MissingPermission);
    }

    private static bool CanGrant(ChannelPermissions actor, ChannelRoleOverride? current, ChannelOverrideRequest request) =>
        Allowed(request.ViewChannel, current?.ViewChannel, actor.ViewChannel) &&
        Allowed(request.ReadHistory, current?.ReadHistory, actor.ReadHistory) &&
        Allowed(request.SendMessages, current?.SendMessages, actor.SendMessages) &&
        Allowed(request.ManageMessages, current?.ManageMessages, actor.ManageMessages) &&
        Allowed(request.Connect, current?.Connect, actor.Connect) &&
        Allowed(request.Speak, current?.Speak, actor.Speak) &&
        Allowed(request.Video, current?.Video, actor.Video) &&
        Allowed(request.Stream, current?.Stream, actor.Stream);

    // Newly setting true needs the permission; keeping an existing true, false or inherit is always allowed.
    private static bool Allowed(bool? requested, bool? current, bool actorHas) => requested != true || current == true || actorHas;

    private async Task<ChannelPermissions> PermissionsAfterSaveAsync(Actor actor, Guid channelId, CancellationToken cancellationToken)
    {
        await db.SaveChangesAsync(cancellationToken);
        return await access.InChannelAsync(actor, channelId, cancellationToken) ?? ChannelPermissions.None;
    }

    private async Task<IReadOnlyList<ChannelOverrideResponse>> OverridesAsync(Guid channelId, CancellationToken cancellationToken) =>
        (await db.ChannelRoleOverrides.Where(item => item.ChannelId == channelId).ToListAsync(cancellationToken))
            .Select(Describe).ToList();

    private Task<List<Channel>> LiveChannelsAsync(CancellationToken cancellationToken) =>
        db.Channels.Where(channel => channel.DeletedAt == null)
            .OrderBy(channel => channel.Position).ThenBy(channel => channel.Id)
            .ToListAsync(cancellationToken);

    // Channel positions have no unique index, so a single pass is enough.
    private async Task RenumberAsync(List<Channel> ordered, CancellationToken cancellationToken)
    {
        for (int index = 0; index < ordered.Count; index++)
        {
            var id = ordered[index].Id;
            int position = index;
            ordered[index].Position = position;

            await db.Channels.Where(channel => channel.Id == id)
                .ExecuteUpdateAsync(setters => setters.SetProperty(channel => channel.Position, position), cancellationToken);
        }
    }

    private static ChannelResponse Describe(Channel channel, ChannelPermissions permissions, IEnumerable<ChannelRoleOverride>? overrides) =>
        new(channel.Id, channel.Name, channel.Topic, channel.Type, channel.Position, channel.SlowmodeSeconds, permissions, overrides?.Select(Describe).ToList());

    private static ChannelResponse WithOverrides(Channel channel, ChannelPermissions permissions, IReadOnlyList<ChannelOverrideResponse> overrides) =>
        new(channel.Id, channel.Name, channel.Topic, channel.Type, channel.Position, channel.SlowmodeSeconds, permissions, overrides);

    private static ChannelOverrideResponse Describe(ChannelRoleOverride item) =>
        new(item.RoleId, item.ViewChannel, item.ReadHistory, item.SendMessages, item.ManageMessages,
            item.Connect, item.Speak, item.Video, item.Stream);
}
