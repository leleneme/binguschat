// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Data;
using Binguschat.Id.Database;
using Binguschat.Id.Database.Models;
using Binguschat.Id.Models;
using Binguschat.Id.Models.Responses;
using Binguschat.Id.Services.Core;
using Microsoft.EntityFrameworkCore;

namespace Binguschat.Id.Services.Domain;

public sealed class AccountService(
    IdDbContext db, PasswordHasher passwords, SessionService sessions, IEmailService email, BlobMaintenance maintenance, UsernameReservations reservations)
{
    public async Task<Outcome<EmailChangeResponse>> ChangeEmailAsync(
        Guid userId, Guid sessionId, string address, string password, CancellationToken cancellationToken)
    {
        var candidate = await db.Users.SingleOrDefaultAsync(user => user.Id == userId, cancellationToken);
        var valid = await passwords.VerifyAsync(password, candidate?.PasswordHash);

        if (valid is null)
        {
            return Outcome<EmailChangeResponse>.Fail(ServiceError.Busy);
        }

        if (valid != true || candidate is null)
        {
            return Outcome<EmailChangeResponse>.Fail(ServiceError.InvalidCredentials);
        }

        address = address.ToLowerInvariant();
        var token = Secrets.Generate();
        var expiresAt = DateTimeOffset.UtcNow.AddHours(1);
        string? previousAddress = null;
        Outcome<bool> result;

        try
        {
            result = await sessions.WithSessionAsync(userId, sessionId, async (user, now) =>
            {
                if (user.PasswordHash != candidate.PasswordHash || user.SecurityGeneration != candidate.SecurityGeneration)
                {
                    return Outcome<bool>.Fail(ServiceError.InvalidCredentials);
                }

                if (user.Email == address || await db.Users.AnyAsync(account => account.Email == address, cancellationToken) ||
                    await db.EmailChanges.AnyAsync(change => change.UserId != userId && change.Email == address && change.ExpiresAt > now, cancellationToken))
                {
                    return Outcome<bool>.Fail(ServiceError.EmailConflict);
                }

                if (!await EmailSendLimits.TryConsumeAsync(db, userId, EmailPurpose.EmailChange, now, cancellationToken))
                {
                    return Outcome<bool>.Fail(ServiceError.EmailRateLimited);
                }

                // Expired reservations may be reclaimed. Current verified email remains intact.
                await db.EmailChanges.Where(change => change.UserId == userId || (change.Email == address && change.ExpiresAt <= now))
                    .ExecuteDeleteAsync(cancellationToken);

                db.EmailChanges.Add(new EmailChange
                {
                    UserId = userId,
                    Email = address,
                    SecretHash = Secrets.Hash(token),
                    SecurityGeneration = user.SecurityGeneration,
                    ExpiresAt = expiresAt
                });
                await db.SaveChangesAsync(cancellationToken);

                previousAddress = user.EmailVerified ? user.Email : null;
                return Outcome<bool>.Success(true);
            }, cancellationToken, IsolationLevel.Serializable);
        }
        catch (Exception error) when (DatabaseFailures.IsUnique(error))
        {
            return Outcome<EmailChangeResponse>.Fail(ServiceError.EmailConflict);
        }

        if (result.Error is { } failure)
        {
            return Outcome<EmailChangeResponse>.Fail(failure);
        }

        bool pending = await db.EmailChanges.AnyAsync(change => change.UserId == userId &&
            change.SecretHash.SequenceEqual(Secrets.Hash(token)) && change.ExpiresAt > DateTimeOffset.UtcNow &&
            db.Users.Any(user => user.Id == userId && user.State == "active"), cancellationToken);

        if (!pending)
        {
            return Outcome<EmailChangeResponse>.Success(new EmailChangeResponse(false));
        }

        bool sent = await email.SendEmailChangeAsync(address, token, expiresAt, cancellationToken);

        if (previousAddress is not null && await db.Users.AnyAsync(user => user.Id == userId && user.State == "active", cancellationToken))
        {
            await email.SendEmailChangeNoticeAsync(previousAddress, cancellationToken);
        }

        return Outcome<EmailChangeResponse>.Success(new EmailChangeResponse(sent));
    }

    public async Task<Outcome<bool>> ConfirmEmailChangeAsync(string token, CancellationToken cancellationToken)
    {
        var hash = Secrets.Hash(token);
        var candidate = await db.EmailChanges.SingleOrDefaultAsync(change => change.SecretHash.SequenceEqual(hash), cancellationToken);
        if (candidate is null)
        {
            return Outcome<bool>.Fail(ServiceError.InvalidEmailChange);
        }

        try
        {
            await using var transaction = await db.Database.BeginTransactionAsync(IsolationLevel.Serializable, cancellationToken);

            var users = db.Users.Where(user => user.Id == candidate.UserId && user.State == "active" &&
                user.SecurityGeneration == candidate.SecurityGeneration);
            int active = await users.ExecuteUpdateAsync(setters => setters.SetProperty(user => user.Version, Guid.NewGuid()), cancellationToken);
            var now = DateTimeOffset.UtcNow;

            if (active == 0 || await db.EmailChanges.Where(change => change.UserId == candidate.UserId &&
                change.SecretHash.SequenceEqual(hash) && change.ExpiresAt > now).ExecuteDeleteAsync(cancellationToken) == 0)
            {
                return Outcome<bool>.Fail(ServiceError.InvalidEmailChange);
            }

            if (await db.Users.AnyAsync(user => user.Id != candidate.UserId && user.Email == candidate.Email, cancellationToken))
            {
                return Outcome<bool>.Fail(ServiceError.EmailConflict);
            }

            await users.ExecuteUpdateAsync(setters => setters
                .SetProperty(user => user.Email, candidate.Email)
                .SetProperty(user => user.EmailVerified, true)
                .SetProperty(user => user.ActivationPending, false)
                .SetProperty(user => user.UpdatedAt, now), cancellationToken);

            await db.EmailVerifications.Where(item => item.UserId == candidate.UserId).ExecuteDeleteAsync(cancellationToken);
            await db.AccountTokens.Where(item => item.UserId == candidate.UserId).ExecuteDeleteAsync(cancellationToken);

            await transaction.CommitAsync(cancellationToken);
            return Outcome<bool>.Success(true);
        }
        catch (Exception error) when (DatabaseFailures.IsUnique(error))
        {
            return Outcome<bool>.Fail(ServiceError.EmailConflict);
        }
        catch (Exception error) when (DatabaseFailures.IsConcurrency(error))
        {
            return Outcome<bool>.Fail(ServiceError.Busy);
        }
    }

    public async Task<Outcome<bool>> DeleteAsync(
        Guid userId, Guid sessionId, string password, CancellationToken cancellationToken)
    {
        var candidate = await db.Users.SingleOrDefaultAsync(user => user.Id == userId, cancellationToken);
        var valid = await passwords.VerifyAsync(password, candidate?.PasswordHash);
        if (valid is null)
        {
            return Outcome<bool>.Fail(ServiceError.Busy);
        }

        if (valid != true || candidate is null)
        {
            return Outcome<bool>.Fail(ServiceError.InvalidCredentials);
        }

        return await sessions.WithSessionAsync(userId, sessionId, async (user, now) =>
        {
            if (user.PasswordHash != candidate.PasswordHash || user.SecurityGeneration != candidate.SecurityGeneration)
            {
                return Outcome<bool>.Fail(ServiceError.InvalidCredentials);
            }

            await DeleteLockedAsync(user, now, cancellationToken);
            return Outcome<bool>.Success(true);
        }, cancellationToken, IsolationLevel.Serializable);
    }

    // Caller must hold the user row lock inside a serializable transaction.
    internal async Task DeleteLockedAsync(User user, DateTimeOffset now, CancellationToken cancellationToken)
    {
        var userId = user.Id;

        await maintenance.ScheduleAsync(user.AvatarBlob, cancellationToken);
        await reservations.ReserveAsync(user.Username!, now, cancellationToken);

        await db.DataExports.Where(item => item.UserId == userId).ExecuteDeleteAsync(cancellationToken);
        await db.IdSessions.Where(item => item.UserId == userId).ExecuteDeleteAsync(cancellationToken);
        await db.AccountTokens.Where(item => item.UserId == userId).ExecuteDeleteAsync(cancellationToken);
        await db.EmailChanges.Where(item => item.UserId == userId).ExecuteDeleteAsync(cancellationToken);
        await db.EmailVerifications.Where(item => item.UserId == userId).ExecuteDeleteAsync(cancellationToken);
        await db.EmailSendLimits.Where(item => item.UserId == userId).ExecuteDeleteAsync(cancellationToken);

        await db.Users.Where(account => account.Id == userId).ExecuteUpdateAsync(setters => setters
            .SetProperty(account => account.State, "deleted")
            .SetProperty(account => account.Username, (string?)null)
            .SetProperty(account => account.DisplayName, (string?)null)
            .SetProperty(account => account.Bio, "")
            .SetProperty(account => account.AvatarBlob, (string?)null)
            .SetProperty(account => account.Email, (string?)null)
            .SetProperty(account => account.PasswordHash, (string?)null)
            .SetProperty(account => account.RecoveryCodeHash, (byte[]?)null)
            .SetProperty(account => account.EmailVerified, false)
            .SetProperty(account => account.ActivationPending, false)
            .SetProperty(account => account.UsernameChangedAt, (DateTimeOffset?)null)
            .SetProperty(account => account.DeletedAt, now)
            .SetProperty(account => account.UpdatedAt, now)
            .SetProperty(account => account.SecurityGeneration, account => account.SecurityGeneration + 1)
            .SetProperty(account => account.ProfileVersion, account => account.ProfileVersion + 1), cancellationToken);
    }
}
