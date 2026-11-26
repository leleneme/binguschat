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
using Binguschat.Id.Models.Responses;
using Binguschat.Id.Services.Core;
using Microsoft.EntityFrameworkCore;

namespace Binguschat.Id.Services.Domain;

public sealed class SessionService(IdDbContext db, AppConfig config, PasswordHasher passwords)
{
    public Task<Outcome<MeResponse>> GetMeAsync(Guid userId, Guid sessionId, CancellationToken cancellationToken) =>
        WithSessionAsync(userId, sessionId, (user, now) =>
        {
            var avatar = user.AvatarBlob is null
                ? null
                : $"{config.Issuer}/avatars/{Path.GetFileName(user.AvatarBlob)}";

            return Task.FromResult(Outcome<MeResponse>.Success(new MeResponse(
                user.Id, config.Issuer, user.Username!, user.DisplayName!, user.Bio,
                avatar, user.ProfileVersion, user.Email!, user.EmailVerified,
                user.ActivationPending, sessionId, now.AddDays(30))));
        }, cancellationToken);

    public Task<Outcome<List<SessionResponse>>> ListAsync(Guid userId, Guid sessionId, CancellationToken cancellationToken) =>
        WithSessionAsync(userId, sessionId, async (_, now) =>
        {
            var sessions = await db.IdSessions
                .Where(session => session.UserId == userId && session.ExpiresAt > now)
                .OrderByDescending(session => session.CreatedAt)
                .ThenBy(session => session.Id)
                .Select(session => new SessionResponse(
                    session.Id, session.CreatedAt, session.LastActivityAt,
                    session.ExpiresAt, session.Id == sessionId))
                .ToListAsync(cancellationToken);

            return Outcome<List<SessionResponse>>.Success(sessions);
        }, cancellationToken);

    public Task<Outcome<bool>> RevokeAsync(
        Guid userId, Guid sessionId, Guid targetId, CancellationToken cancellationToken) =>
        WithSessionAsync(userId, sessionId, async (_, _) =>
        {
            // An absent or foreign session receives the same idempotent response.
            await db.IdSessions.Where(session => session.UserId == userId && session.Id == targetId)
                .ExecuteDeleteAsync(cancellationToken);

            return Outcome<bool>.Success(true);
        }, cancellationToken);

    public Task<Outcome<bool>> LogoutAllAsync(
        Guid userId, Guid sessionId, string password, CancellationToken cancellationToken) =>
        WithPasswordAsync(userId, sessionId, password, async (_, now) =>
        {
            await db.Users.Where(account => account.Id == userId).ExecuteUpdateAsync(setters => setters
                .SetProperty(account => account.SecurityGeneration, account => account.SecurityGeneration + 1)
                .SetProperty(account => account.UpdatedAt, now), cancellationToken);

            await db.EmailChanges.Where(change => change.UserId == userId).ExecuteDeleteAsync(cancellationToken);
            await db.AccountTokens.Where(token => token.UserId == userId).ExecuteDeleteAsync(cancellationToken);
            await db.IdSessions.Where(session => session.UserId == userId).ExecuteDeleteAsync(cancellationToken);

            return Outcome<bool>.Success(true);
        }, cancellationToken);

    /// <summary>
    /// Runs <paramref name="action"/> like <see cref="WithSessionAsync{T}"/> once <paramref name="password"/> is verified,
    /// failing if the password or security generation changed in between. <paramref name="prepare"/> runs after
    /// verification and before the transaction, for work too slow to do inside it.
    /// </summary>
    internal async Task<Outcome<T>> WithPasswordAsync<T>(
        Guid userId,
        Guid sessionId,
        string password,
        Func<User, DateTimeOffset, Task<Outcome<T>>> action,
        CancellationToken cancellationToken,
        IsolationLevel isolation = IsolationLevel.ReadCommitted,
        ServiceError uniqueViolation = ServiceError.Busy,
        Func<Task<ServiceError?>>? prepare = null)
    {
        var candidate = await db.Users.AsNoTracking().SingleOrDefaultAsync(user => user.Id == userId, cancellationToken);
        var valid = await passwords.VerifyAsync(password, candidate?.PasswordHash);

        if (valid is null)
        {
            return Outcome<T>.Fail(ServiceError.Busy);
        }

        if (valid != true || candidate is null)
        {
            return Outcome<T>.Fail(ServiceError.InvalidCredentials);
        }

        if (prepare is not null && await prepare() is { } failure)
        {
            return Outcome<T>.Fail(failure);
        }

        return await WithSessionAsync(userId, sessionId, (user, now) =>
            user.PasswordHash != candidate.PasswordHash || user.SecurityGeneration != candidate.SecurityGeneration
                ? Task.FromResult(Outcome<T>.Fail(ServiceError.InvalidCredentials))
                : action(user, now),
            cancellationToken, isolation, uniqueViolation);
    }

    internal async Task<Outcome<T>> WithSessionAsync<T>(
        Guid userId,
        Guid sessionId,
        Func<User, DateTimeOffset, Task<Outcome<T>>> action,
        CancellationToken cancellationToken,
        IsolationLevel isolation = IsolationLevel.ReadCommitted,
        ServiceError uniqueViolation = ServiceError.Busy)
    {
        try
        {
            await using var transaction = await db.Database.BeginTransactionAsync(isolation, cancellationToken);
            var users = db.Users.Where(user => user.Id == userId && user.State == "active");

            int active = await users.ExecuteUpdateAsync(
                setters => setters.SetProperty(user => user.Version, Guid.NewGuid()), cancellationToken);

            var now = DateTimeOffset.UtcNow;
            int renewed = await db.IdSessions
                .Where(session => session.Id == sessionId && session.UserId == userId && session.ExpiresAt > now)
                .ExecuteUpdateAsync(setters => setters
                    .SetProperty(session => session.LastActivityAt, now)
                    .SetProperty(session => session.ExpiresAt, now.AddDays(30)), cancellationToken);

            if (active == 0 || renewed == 0)
            {
                return Outcome<T>.Fail(ServiceError.InvalidSession);
            }

            var user = await users.SingleAsync(cancellationToken);
            var result = await action(user, now);

            if (result.Error is null)
            {
                await transaction.CommitAsync(cancellationToken);
            }

            return result;
        }
        catch (Exception error) when (DatabaseFailures.IsConcurrency(error))
        {
            return Outcome<T>.Fail(ServiceError.Busy);
        }
        catch (Exception error) when (DatabaseFailures.IsUnique(error))
        {
            return Outcome<T>.Fail(uniqueViolation);
        }
    }
}
