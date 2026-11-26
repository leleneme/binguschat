// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Data;
using Binguschat.Id.Configuration;
using Binguschat.Id.Database;
using Binguschat.Id.Database.Models;
using Binguschat.Id.Models;
using Binguschat.Id.Models.Requests;
using Binguschat.Id.Models.Responses;
using Binguschat.Id.Services.Core;
using Microsoft.EntityFrameworkCore;

namespace Binguschat.Id.Services.Domain;

public sealed class ProfileService(IdDbContext db, AppConfig config, SessionService sessions, BlobMaintenance maintenance, PasswordHasher passwords, UsernameReservations reservations)
{
    public async Task<Outcome<ProfileResponse>> ChangeUsernameAsync(
        Guid userId, Guid sessionId, string username, string password, CancellationToken cancellationToken)
    {
        var candidate = await db.Users.SingleOrDefaultAsync(user => user.Id == userId, cancellationToken);
        var valid = await passwords.VerifyAsync(password, candidate?.PasswordHash);

        if (valid is null)
        {
            return Outcome<ProfileResponse>.Fail(ServiceError.Busy);
        }

        if (valid != true || candidate is null)
        {
            return Outcome<ProfileResponse>.Fail(ServiceError.InvalidCredentials);
        }

        username = username.ToLowerInvariant();

        return await sessions.WithSessionAsync(userId, sessionId, async (user, now) =>
        {
            if (user.PasswordHash != candidate.PasswordHash || user.SecurityGeneration != candidate.SecurityGeneration)
            {
                return Outcome<ProfileResponse>.Fail(ServiceError.InvalidCredentials);
            }

            if (user.Username == username)
            {
                return Outcome<ProfileResponse>.Success(ToResponse(user));
            }

            if (user.UsernameChangedAt is { } changedAt && changedAt.AddDays(30) > now)
            {
                return Outcome<ProfileResponse>.Fail(ServiceError.UsernameCooldown);
            }

            if (await reservations.IsReservedAsync(username, now, cancellationToken) ||
                await db.Users.AnyAsync(account => account.Username == username, cancellationToken))
            {
                return Outcome<ProfileResponse>.Fail(ServiceError.UsernameConflict);
            }

            await reservations.ReserveAsync(user.Username!, now, cancellationToken);

            await db.Users.Where(account => account.Id == userId).ExecuteUpdateAsync(setters => setters
                .SetProperty(account => account.Username, username)
                .SetProperty(account => account.UsernameChangedAt, now)
                .SetProperty(account => account.UpdatedAt, now)
                .SetProperty(account => account.ProfileVersion, account => account.ProfileVersion + 1), cancellationToken);

            user.Username = username;
            user.ProfileVersion++;
            return Outcome<ProfileResponse>.Success(ToResponse(user));
        }, cancellationToken, IsolationLevel.Serializable, ServiceError.UsernameConflict);
    }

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
