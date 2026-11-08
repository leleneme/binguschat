// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Id.Configuration;
using Binguschat.Id.Database;
using Binguschat.Id.Database.Models;
using Binguschat.Id.Models;
using Binguschat.Id.Models.Requests;
using Binguschat.Id.Models.Responses;
using Microsoft.EntityFrameworkCore;

namespace Binguschat.Id.Services.Domain;

public sealed class ProfileService(IdDbContext db, AppConfig config, SessionService sessions, BlobMaintenance maintenance)
{
    public Task<Outcome<ProfileResponse>> UpdateAsync(
        Guid userId, Guid sessionId, UpdateProfileRequest request, CancellationToken cancellationToken) =>
        sessions.WithSessionAsync(userId, sessionId, async (user, now) =>
        {
            var displayName = request.DisplayName ?? user.DisplayName!;
            var bio = request.Bio ?? user.Bio;

            if (displayName != user.DisplayName || bio != user.Bio)
            {
                await db.Users.Where(account => account.Id == userId).ExecuteUpdateAsync(setters => setters
                    .SetProperty(account => account.DisplayName, displayName)
                    .SetProperty(account => account.Bio, bio)
                    .SetProperty(account => account.ProfileVersion, account => account.ProfileVersion + 1)
                    .SetProperty(account => account.UpdatedAt, now), cancellationToken);

                user.DisplayName = displayName;
                user.Bio = bio;
                user.ProfileVersion++;
            }

            return Outcome<ProfileResponse>.Success(ToResponse(user));
        }, cancellationToken);

    public Task<Outcome<ProfileResponse>> RemoveAvatarAsync(
        Guid userId, Guid sessionId, CancellationToken cancellationToken) =>
        sessions.WithSessionAsync(userId, sessionId, async (user, now) =>
        {
            if (user.AvatarBlob is not null)
            {
                await db.Users.Where(account => account.Id == userId).ExecuteUpdateAsync(setters => setters
                    .SetProperty(account => account.AvatarBlob, (string?)null)
                    .SetProperty(account => account.ProfileVersion, account => account.ProfileVersion + 1)
                    .SetProperty(account => account.UpdatedAt, now), cancellationToken);

                await maintenance.ScheduleAsync(user.AvatarBlob, cancellationToken);
                user.AvatarBlob = null;
                user.ProfileVersion++;
            }

            return Outcome<ProfileResponse>.Success(ToResponse(user));
        }, cancellationToken);

    private ProfileResponse ToResponse(User user) => new(
        user.Username!, user.DisplayName!, user.Bio,
        user.AvatarBlob is null ? null : $"{config.Issuer}/avatars/{Path.GetFileName(user.AvatarBlob)}",
        user.ProfileVersion);
}
