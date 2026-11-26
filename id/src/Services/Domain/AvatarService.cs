// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Security.Cryptography;
using Binguschat.Id.Configuration;
using Binguschat.Id.Database;
using Binguschat.Id.Models;
using Binguschat.Id.Models.Responses;
using Binguschat.Id.Services.Core;
using Microsoft.EntityFrameworkCore;

namespace Binguschat.Id.Services.Domain;

public sealed class AvatarService(
    IdDbContext db,
    AppConfig config,
    AvatarImageProcessor images,
    IBlobStorage blobs,
    BlobMaintenance maintenance,
    SessionService sessions)
{
    public async Task<Outcome<AvatarResponse>> UploadAsync(
        Guid userId,
        Guid sessionId,
        Stream input,
        string contentType,
        CancellationToken cancellationToken)
    {
        var image = await images.ProcessAsync(input, contentType, cancellationToken);

        if (image.Error is { } imageError)
        {
            return Outcome<AvatarResponse>.Fail(imageError);
        }

        var hash = Convert.ToHexStringLower(SHA256.HashData(image.Value!));
        var id = BlobId(hash);
        using var content = new MemoryStream(image.Value!);
        var reference = blobs.GetReference("avatars", id);

        return await sessions.WithSessionAsync(userId, sessionId, async (user, now) =>
        {
            await maintenance.LockAsync(reference, cancellationToken);
            await blobs.PutAsync("avatars", id, content, cancellationToken);

            bool changed = user.AvatarBlob != reference;

            if (changed)
            {
                await maintenance.ScheduleAsync(user.AvatarBlob, cancellationToken);
                await db.Users.Where(account => account.Id == userId).ExecuteUpdateAsync(setters => setters
                    .SetProperty(account => account.AvatarBlob, reference)
                    .SetProperty(account => account.ProfileVersion, account => account.ProfileVersion + 1)
                    .SetProperty(account => account.UpdatedAt, now), cancellationToken);
            }

            var response = new AvatarResponse(
                $"{config.Issuer}/avatars/{hash}.webp",
                user.ProfileVersion + (changed ? 1 : 0));

            return Outcome<AvatarResponse>.Success(response);
        }, cancellationToken);
    }

    public static string BlobId(string hash) => $"{hash[..2]}/{hash[2..4]}/{hash}.webp";
}
