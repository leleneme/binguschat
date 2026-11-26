// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Id.Database;
using Binguschat.Id.Database.Models;
using Binguschat.Id.Models;
using Binguschat.Id.Models.Responses;
using Binguschat.Id.Services.Core;
using Microsoft.EntityFrameworkCore;

namespace Binguschat.Id.Services.Domain;

public sealed class PasswordService(
    IdDbContext db, PasswordHasher passwords, SessionService sessions, IEmailService email)
{
    public async Task<Outcome<RecoveryCodeResponse>> ChangeAsync(
        Guid userId, Guid sessionId, string currentPassword, string newPassword, CancellationToken cancellationToken)
    {
        var candidate = await db.Users.SingleOrDefaultAsync(user => user.Id == userId, cancellationToken);
        var valid = await passwords.VerifyAsync(currentPassword, candidate?.PasswordHash);

        if (valid is null)
        {
            return Outcome<RecoveryCodeResponse>.Fail(ServiceError.Busy);
        }

        if (valid != true || candidate is null)
        {
            return Outcome<RecoveryCodeResponse>.Fail(ServiceError.InvalidCredentials);
        }

        var hash = await passwords.HashAsync(newPassword);

        if (hash is null)
        {
            return Outcome<RecoveryCodeResponse>.Fail(ServiceError.Busy);
        }

        return await sessions.WithSessionAsync(userId, sessionId, async (user, now) =>
        {
            if (user.PasswordHash != candidate.PasswordHash || user.SecurityGeneration != candidate.SecurityGeneration)
            {
                return Outcome<RecoveryCodeResponse>.Fail(ServiceError.InvalidCredentials);
            }

            return Outcome<RecoveryCodeResponse>.Success(await ReplaceCredentialsAsync(userId, hash, now, cancellationToken));
        }, cancellationToken);
    }

    public async Task<Outcome<RecoveryCodeResponse>> RegenerateAsync(
        Guid userId, Guid sessionId, string password, CancellationToken cancellationToken)
    {
        var candidate = await db.Users.SingleOrDefaultAsync(user => user.Id == userId, cancellationToken);
        var valid = await passwords.VerifyAsync(password, candidate?.PasswordHash);

        if (valid is null)
        {
            return Outcome<RecoveryCodeResponse>.Fail(ServiceError.Busy);
        }

        if (valid != true || candidate is null)
        {
            return Outcome<RecoveryCodeResponse>.Fail(ServiceError.InvalidCredentials);
        }

        return await sessions.WithSessionAsync(userId, sessionId, async (user, now) =>
        {
            if (user.PasswordHash != candidate.PasswordHash || user.SecurityGeneration != candidate.SecurityGeneration)
            {
                return Outcome<RecoveryCodeResponse>.Fail(ServiceError.InvalidCredentials);
            }

            var code = Secrets.Generate();
            await db.Users.Where(account => account.Id == userId).ExecuteUpdateAsync(setters => setters
                .SetProperty(account => account.RecoveryCodeHash, Secrets.Hash(code))
                .SetProperty(account => account.UpdatedAt, now), cancellationToken);

            return Outcome<RecoveryCodeResponse>.Success(new RecoveryCodeResponse(code));
        }, cancellationToken);
    }

    public async Task ProcessResetRequestAsync(string login, CancellationToken cancellationToken)
    {
        bool byEmail = login.Contains('@');
        string token;
        string address;
        DateTimeOffset expiresAt;

        await using (var transaction = await db.Database.BeginTransactionAsync(cancellationToken))
        {
            var users = db.Users.Where(user => user.State == "active" && user.EmailVerified &&
                (byEmail ? user.Email == login : user.Username == login));

            if (await users.ExecuteUpdateAsync(setters => setters.SetProperty(user => user.Version, Guid.NewGuid()), cancellationToken) == 0)
            {
                return;
            }

            var user = await users.SingleAsync(cancellationToken);

            // Throttled requests keep the outstanding token, so repeated requests cannot keep invalidating it.
            if (!await EmailSendLimits.TryConsumeAsync(
                db, user.Id, EmailPurpose.PasswordReset, DateTimeOffset.UtcNow, cancellationToken))
            {
                return;
            }

            token = Secrets.Generate();
            address = user.Email!;
            expiresAt = DateTimeOffset.UtcNow.AddHours(1);

            await db.AccountTokens.Where(item => item.UserId == user.Id).ExecuteDeleteAsync(cancellationToken);

            db.AccountTokens.Add(new AccountToken
            {
                UserId = user.Id,
                SecretHash = Secrets.Hash(token),
                SecurityGeneration = user.SecurityGeneration,
                ExpiresAt = expiresAt
            });
            await db.SaveChangesAsync(cancellationToken);
            await transaction.CommitAsync(cancellationToken);
        }

        // Skip queued mail whose credential was invalidated before submission.
        if (!await db.AccountTokens.AnyAsync(item => item.SecretHash.SequenceEqual(Secrets.Hash(token)) &&
            item.ExpiresAt > DateTimeOffset.UtcNow && db.Users.Any(user => user.Id == item.UserId && user.State == "active"), cancellationToken))
        {
            return;
        }

        // One delivery attempt; users can request a replacement if submission fails.
        await email.SendPasswordResetAsync(address, token, expiresAt, cancellationToken);
    }

    public async Task<Outcome<RecoveryCodeResponse>> RecoverAsync(
        string? username, string credential, string newPassword, CancellationToken cancellationToken)
    {
        var secretHash = Secrets.Hash(credential);
        var token = username is null
            ? await db.AccountTokens.SingleOrDefaultAsync(item => item.SecretHash.SequenceEqual(secretHash), cancellationToken)
            : null;

        var candidate = username is null
            ? token is null ? null : await db.Users.SingleOrDefaultAsync(user => user.Id == token.UserId, cancellationToken)
            : await db.Users.SingleOrDefaultAsync(user => user.Username == username.ToLowerInvariant(), cancellationToken);

        if (candidate is null || candidate.State != "active" ||
            (username is null
                ? token is null || token.ExpiresAt <= DateTimeOffset.UtcNow || !candidate.EmailVerified || token.SecurityGeneration != candidate.SecurityGeneration
                : candidate.RecoveryCodeHash is null || !Secrets.Matches(credential, candidate.RecoveryCodeHash)))
        {
            return Outcome<RecoveryCodeResponse>.Fail(ServiceError.InvalidRecoveryCredential);
        }

        var hash = await passwords.HashAsync(newPassword);

        if (hash is null)
        {
            return Outcome<RecoveryCodeResponse>.Fail(ServiceError.Busy);
        }

        try
        {
            await using var transaction = await db.Database.BeginTransactionAsync(cancellationToken);

            var recoveryCodeHash = candidate.RecoveryCodeHash;

            int active = await db.Users.Where(user => user.Id == candidate.Id && user.State == "active" &&
                user.SecurityGeneration == candidate.SecurityGeneration &&
                (username == null || user.RecoveryCodeHash == recoveryCodeHash))
                .ExecuteUpdateAsync(setters => setters.SetProperty(user => user.Version, Guid.NewGuid()), cancellationToken);

            if (active == 0)
            {
                return Outcome<RecoveryCodeResponse>.Fail(ServiceError.InvalidRecoveryCredential);
            }

            var now = DateTimeOffset.UtcNow;

            if (username is null && await db.AccountTokens.Where(item => item.UserId == candidate.Id &&
                item.SecretHash.SequenceEqual(secretHash) && item.ExpiresAt > now &&
                item.SecurityGeneration == candidate.SecurityGeneration).ExecuteDeleteAsync(cancellationToken) == 0)
            {
                return Outcome<RecoveryCodeResponse>.Fail(ServiceError.InvalidRecoveryCredential);
            }

            var response = await ReplaceCredentialsAsync(candidate.Id, hash, now, cancellationToken);
            await transaction.CommitAsync(cancellationToken);
            return Outcome<RecoveryCodeResponse>.Success(response);
        }
        catch (Exception error) when (DatabaseFailures.IsConcurrency(error))
        {
            return Outcome<RecoveryCodeResponse>.Fail(ServiceError.Busy);
        }
    }

    private async Task<RecoveryCodeResponse> ReplaceCredentialsAsync(
        Guid userId, string passwordHash, DateTimeOffset now, CancellationToken cancellationToken)
    {
        var code = Secrets.Generate();
        await db.Users.Where(user => user.Id == userId).ExecuteUpdateAsync(setters => setters
            .SetProperty(user => user.PasswordHash, passwordHash)
            .SetProperty(user => user.RecoveryCodeHash, Secrets.Hash(code))
            .SetProperty(user => user.SecurityGeneration, user => user.SecurityGeneration + 1)
            .SetProperty(user => user.UpdatedAt, now), cancellationToken);

        await db.IdSessions.Where(session => session.UserId == userId).ExecuteDeleteAsync(cancellationToken);
        await db.EmailChanges.Where(change => change.UserId == userId).ExecuteDeleteAsync(cancellationToken);
        await db.AccountTokens.Where(token => token.UserId == userId).ExecuteDeleteAsync(cancellationToken);

        return new RecoveryCodeResponse(code);
    }
}
