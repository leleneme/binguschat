// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Security.Cryptography;
using Binguschat.Guild.Database;
using Binguschat.Guild.Database.Models;
using Binguschat.Guild.Models;
using Binguschat.Guild.Models.Requests;
using Binguschat.Guild.Models.Responses;
using Binguschat.Guild.Services.Core;
using Microsoft.EntityFrameworkCore;

namespace Binguschat.Guild.Services.Domain;

public sealed class GuildService(
    GuildDbContext db, GuildAdministration administration, GuildIdentity identity, GuildIconProcessor icons, GuildIconStorage iconStorage)
{
    public async Task<GuildResponse> GetAsync(CancellationToken cancellationToken) =>
        Describe(await db.GuildSettings.SingleAsync(cancellationToken));

    public static GuildResponse Describe(GuildSettings guild) => new(
        guild.GuildId, guild.Origin, guild.Name, guild.MembershipMode, guild.OwnerMemberId,
        guild.IconHash is null ? null : $"{guild.Origin}/icons/{guild.IconHash}.webp", guild.IconHash);

    public async Task<Outcome<GuildResponse>> UpdateAsync(Guid actorId, UpdateGuildRequest request, CancellationToken cancellationToken)
    {
        long sequence = 0;

        var result = await administration.RunAsync<GuildResponse>(actorId, async (actor, now) =>
        {
            if (!actor.Permissions.ManageGuild)
            {
                return Outcome<GuildResponse>.Fail(GuildAdministration.MissingPermission);
            }

            var guild = await db.GuildSettings.SingleAsync(cancellationToken);
            var name = request.Name ?? guild.Name;
            var mode = request.MembershipMode ?? guild.MembershipMode;

            await db.GuildSettings.Where(item => item.Id == 1).ExecuteUpdateAsync(setters => setters
                .SetProperty(item => item.Name, name)
                .SetProperty(item => item.MembershipMode, mode)
                .SetProperty(item => item.UpdatedAt, now), cancellationToken);

            administration.Audit(actor.MemberId, "guild.update", now);
            sequence = await administration.EmitAsync(EventTypes.GuildUpdated, now, cancellationToken);
            guild.Name = name;
            guild.MembershipMode = mode;
            return Outcome<GuildResponse>.Success(Describe(guild));
        }, cancellationToken);

        // Discovery publishes the membership mode from memory; update it only once the change committed.
        if (result.Value is { } guild)
        {
            identity.SetMembershipMode(guild.MembershipMode, sequence);
        }

        return result;
    }

    /// <summary>Replaces the guild icon with a normalized copy of the upload. Repeating an upload changes nothing.</summary>
    public async Task<Outcome<GuildResponse>> SetIconAsync(Guid actorId, Stream input, string contentType, CancellationToken cancellationToken)
    {
        // Check before decoding so members without the permission cannot spend image processing capacity.
        if (await administration.LoadActorAsync(actorId, cancellationToken) is not { } caller)
        {
            return Outcome<GuildResponse>.Fail(GuildSessionService.InvalidSession);
        }

        if (!caller.Permissions.ManageGuild)
        {
            return Outcome<GuildResponse>.Fail(GuildAdministration.MissingPermission);
        }

        var image = await icons.ProcessAsync(input, contentType, cancellationToken);

        if (image.Failure is { } failure)
        {
            return Outcome<GuildResponse>.Fail(failure);
        }

        var hash = Convert.ToHexStringLower(SHA256.HashData(image.Value!));
        await iconStorage.WriteAsync(hash, image.Value!, cancellationToken);

        return await ChangeIconAsync(actorId, hash, cancellationToken);
    }

    public Task<Outcome<GuildResponse>> RemoveIconAsync(Guid actorId, CancellationToken cancellationToken) =>
        ChangeIconAsync(actorId, null, cancellationToken);

    /// <summary>Opens the icon with this hash, if it is the guild's current one.</summary>
    public async Task<Stream?> OpenIconAsync(string hash, CancellationToken cancellationToken) =>
        GuildIconStorage.IsHash(hash) && await db.GuildSettings.AnyAsync(guild => guild.IconHash == hash, cancellationToken)
            ? iconStorage.Open(hash)
            : null;

    private async Task<Outcome<GuildResponse>> ChangeIconAsync(Guid actorId, string? hash, CancellationToken cancellationToken)
    {
        string? previous = null;

        var result = await administration.RunAsync<GuildResponse>(actorId, async (actor, now) =>
        {
            if (!actor.Permissions.ManageGuild)
            {
                return Outcome<GuildResponse>.Fail(GuildAdministration.MissingPermission);
            }

            var guild = await db.GuildSettings.SingleAsync(cancellationToken);

            if (guild.IconHash != hash)
            {
                previous = guild.IconHash;

                await db.GuildSettings.Where(item => item.Id == 1).ExecuteUpdateAsync(setters => setters
                    .SetProperty(item => item.IconHash, hash)
                    .SetProperty(item => item.UpdatedAt, now), cancellationToken);

                administration.Audit(actor.MemberId, "guild.update", now);
                await administration.EmitAsync(EventTypes.GuildUpdated, now, cancellationToken);
                guild.IconHash = hash;
            }

            return Outcome<GuildResponse>.Success(Describe(guild));
        }, cancellationToken);

        if (result.Failure is null && previous is not null)
        {
            iconStorage.Delete(previous);
        }

        return result;
    }
}
