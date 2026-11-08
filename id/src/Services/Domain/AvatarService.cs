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
    BlobMaintenance maintenance)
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
        var reference = $"fs:avatars:{id}";

        try
        {
            await using var transaction = await db.Database.BeginTransactionAsync(cancellationToken);
            var users = db.Users.Where(user => user.Id == userId && user.State == "active");

            int active = await users.ExecuteUpdateAsync(
                setters => setters.SetProperty(user => user.Version, Guid.NewGuid()), cancellationToken);

            var now = DateTimeOffset.UtcNow;
            var sessions = db.IdSessions.Where(session =>
                session.Id == sessionId && session.UserId == userId && session.ExpiresAt > now);

            if (active == 0 || !await sessions.AnyAsync(cancellationToken))
            {
                return Outcome<AvatarResponse>.Fail(ServiceError.InvalidSession);
            }

            var profile = await users
                .Select(user => new { user.AvatarBlob, user.ProfileVersion })
                .SingleAsync(cancellationToken);

            await maintenance.LockAsync(reference, cancellationToken);
            await blobs.PutAsync("avatars", id, content, cancellationToken);

            bool changed = profile.AvatarBlob != reference;

            if (changed)
            {
                await maintenance.ScheduleAsync(profile.AvatarBlob, cancellationToken);
                await users.ExecuteUpdateAsync(setters => setters
                    .SetProperty(user => user.AvatarBlob, reference)
                    .SetProperty(user => user.ProfileVersion, user => user.ProfileVersion + 1)
                    .SetProperty(user => user.UpdatedAt, now), cancellationToken);
            }

            await sessions.ExecuteUpdateAsync(setters => setters
                .SetProperty(session => session.LastActivityAt, now)
                .SetProperty(session => session.ExpiresAt, now.AddDays(30)), cancellationToken);

            await transaction.CommitAsync(cancellationToken);

            var response = new AvatarResponse(
                $"{config.Issuer}/avatars/{hash}.webp",
                profile.ProfileVersion + (changed ? 1 : 0));

            return Outcome<AvatarResponse>.Success(response);
        }
        catch (Exception error) when (DatabaseFailures.IsConcurrency(error) || DatabaseFailures.IsUnique(error))
        {
            return Outcome<AvatarResponse>.Fail(ServiceError.Busy);
        }
    }

    public static string BlobId(string hash) => $"{hash[..2]}/{hash[2..4]}/{hash}.webp";
}
