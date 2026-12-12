// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Security.Cryptography;
using Binguschat.Guild.Database;
using Binguschat.Guild.Database.Models;
using Binguschat.Guild.Http;
using Binguschat.Guild.Models;
using Binguschat.Guild.Models.Responses;
using Binguschat.Guild.Services.Core;
using Microsoft.EntityFrameworkCore;

namespace Binguschat.Guild.Services.Domain;

public sealed class EmojiService(
    GuildDbContext db, GuildAdministration administration, GuildEmojiProcessor processor, GuildEmojiStorage storage, GuildIdentity identity)
{
    public static readonly ApiFailure NotFound = new(404, "emoji_not_found", "Emoji not found");
    public static readonly ApiFailure InvalidName = new(422, "invalid_emoji_name", "Names must be 2 to 32 letters, digits or underscores");
    public static readonly ApiFailure NameTaken = new(409, "emoji_name_taken", "An emoji with this name already exists");

    public async Task<IReadOnlyList<EmojiResponse>> ListAsync(CancellationToken cancellationToken)
    {
        var emojis = await db.GuildEmojis.OrderBy(emoji => emoji.Name).ThenBy(emoji => emoji.Id).ToListAsync(cancellationToken);
        return emojis.Select(emoji => Describe(emoji, identity.Origin)).ToList();
    }

    public static EmojiResponse Describe(GuildEmoji emoji, string origin) =>
        new(emoji.Id, emoji.Name, $"{origin}/emojis/{emoji.Hash}.webp", emoji.Hash, emoji.Animated, emoji.CreatedByMemberId);

    public async Task<Outcome<EmojiResponse>> CreateAsync(
        Guid actorId, string? name, Stream input, string contentType, CancellationToken cancellationToken)
    {
        // Check before decoding so members without the permission cannot spend image processing capacity.
        if (await administration.LoadActorAsync(actorId, cancellationToken) is not { } caller)
        {
            return Outcome<EmojiResponse>.Fail(GuildSessionService.InvalidSession);
        }

        if (!caller.Permissions.ManageEmojis)
        {
            return Outcome<EmojiResponse>.Fail(GuildAdministration.MissingPermission);
        }

        if (!EmojiRules.IsValidName(name))
        {
            return Outcome<EmojiResponse>.Fail(InvalidName);
        }

        var image = await processor.ProcessAsync(input, contentType, cancellationToken);

        if (image.Failure is { } failure)
        {
            return Outcome<EmojiResponse>.Fail(failure);
        }

        var hash = Convert.ToHexStringLower(SHA256.HashData(image.Value!.Content));
        await storage.WriteAsync(hash, image.Value.Content, cancellationToken);

        var result = await administration.RunAsync<EmojiResponse>(actorId, async (actor, now) =>
        {
            if (!actor.Permissions.ManageEmojis)
            {
                return Outcome<EmojiResponse>.Fail(GuildAdministration.MissingPermission);
            }

            if (await db.GuildEmojis.AnyAsync(emoji => emoji.Name == name, cancellationToken))
            {
                return Outcome<EmojiResponse>.Fail(NameTaken);
            }

            var emoji = new GuildEmoji
            {
                Name = name!,
                Hash = hash,
                Animated = image.Value.Animated,
                CreatedByMemberId = actor.MemberId,
                CreatedAt = now,
                UpdatedAt = now
            };

            db.GuildEmojis.Add(emoji);
            await administration.EmitAsync(EventTypes.EmojiCreated, now, cancellationToken, resourceId: emoji.Id);

            return Outcome<EmojiResponse>.Success(Describe(emoji, identity.Origin));
        }, cancellationToken);

        if (result.Failure is not null)
        {
            await DeleteUnusedAsync(hash, cancellationToken);
        }

        return result;
    }

    public Task<Outcome<EmojiResponse>> RenameAsync(Guid actorId, Guid emojiId, string? name, CancellationToken cancellationToken) =>
        administration.RunAsync<EmojiResponse>(actorId, async (actor, now) =>
        {
            if (!actor.Permissions.ManageEmojis)
            {
                return Outcome<EmojiResponse>.Fail(GuildAdministration.MissingPermission);
            }

            var emoji = await db.GuildEmojis.SingleOrDefaultAsync(item => item.Id == emojiId, cancellationToken);

            if (emoji is null)
            {
                return Outcome<EmojiResponse>.Fail(NotFound);
            }

            if (!EmojiRules.IsValidName(name))
            {
                return Outcome<EmojiResponse>.Fail(InvalidName);
            }

            if (emoji.Name != name)
            {
                if (await db.GuildEmojis.AnyAsync(item => item.Name == name, cancellationToken))
                {
                    return Outcome<EmojiResponse>.Fail(NameTaken);
                }

                emoji.Name = name!;
                emoji.UpdatedAt = now;
                await administration.EmitAsync(EventTypes.EmojiUpdated, now, cancellationToken, resourceId: emoji.Id);
            }

            return Outcome<EmojiResponse>.Success(Describe(emoji, identity.Origin));
        }, cancellationToken);

    public async Task<Outcome<bool>> DeleteAsync(Guid actorId, Guid emojiId, CancellationToken cancellationToken)
    {
        string? hash = null;

        var result = await administration.RunAsync<bool>(actorId, async (actor, now) =>
        {
            if (!actor.Permissions.ManageEmojis)
            {
                return Outcome<bool>.Fail(GuildAdministration.MissingPermission);
            }

            var emoji = await db.GuildEmojis.SingleOrDefaultAsync(item => item.Id == emojiId, cancellationToken);

            if (emoji is null)
            {
                return Outcome<bool>.Fail(NotFound);
            }

            hash = emoji.Hash;
            db.GuildEmojis.Remove(emoji);
            await administration.EmitAsync(EventTypes.EmojiDeleted, now, cancellationToken, resourceId: emoji.Id);

            return Outcome<bool>.Success(true);
        }, cancellationToken);

        if (result.Failure is null && hash is not null)
        {
            await DeleteUnusedAsync(hash, cancellationToken);
        }

        return result;
    }

    /// <summary>Opens the image with this hash, if an emoji of the guild uses it.</summary>
    public async Task<Stream?> OpenAsync(string hash, CancellationToken cancellationToken) =>
        GuildIconStorage.IsHash(hash) && await db.GuildEmojis.AnyAsync(emoji => emoji.Hash == hash, cancellationToken)
            ? storage.Open(hash)
            : null;

    public Task<bool> ExistsAsync(Guid emojiId, CancellationToken cancellationToken) =>
        db.GuildEmojis.AnyAsync(emoji => emoji.Id == emojiId, cancellationToken);

    private async Task DeleteUnusedAsync(string hash, CancellationToken cancellationToken)
    {
        if (!await db.GuildEmojis.AnyAsync(emoji => emoji.Hash == hash, cancellationToken))
        {
            storage.Delete(hash);
        }
    }
}
