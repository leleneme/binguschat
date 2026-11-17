// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Globalization;
using System.Security.Cryptography;
using Binguschat.Id.Database;
using Binguschat.Id.Database.Models;
using Binguschat.Id.Models;
using Binguschat.Id.Models.Requests;
using Binguschat.Id.Services.Core;
using Microsoft.EntityFrameworkCore;

namespace Binguschat.Id.Services.Domain;

public sealed class PreparedVerification(string code, string hash)
{
    public string Code { get; } = code;
    public string Hash { get; } = hash;

    public override string ToString() => "PreparedVerification[credentials redacted]";
}

public sealed class EmailVerificationService(IdDbContext db, PasswordHasher passwords, IEmailService email)
{
    private const int MaxAttempts = 5;
    private const int MaxSendsPerHour = 5;

    public async Task<PreparedVerification?> PrepareAsync()
    {
        var code = RandomNumberGenerator.GetInt32(100_000_000).ToString("D8", CultureInfo.InvariantCulture);
        var hash = await passwords.HashAsync(code, HashPriority.Low);

        return hash is null ? null : new PreparedVerification(code, hash);
    }

    public static EmailVerification NewVerification(Guid userId, string address, PreparedVerification prepared)
    {
        var now = DateTimeOffset.UtcNow;

        return new EmailVerification
        {
            UserId = userId,
            Email = address,
            CodeHash = prepared.Hash,
            CreatedAt = now,
            ExpiresAt = now.AddMinutes(10),
            NextSendAt = now.AddMinutes(1),
            SendWindowStartedAt = now
        };
    }

    public async Task<bool> DeliverAsync(
        EmailVerification verification,
        PreparedVerification prepared,
        CancellationToken cancellationToken)
    {
        if (verification.ExpiresAt <= DateTimeOffset.UtcNow)
        {
            return false;
        }

        bool pending = await db.EmailVerifications.AnyAsync(item => item.UserId == verification.UserId &&
            item.Id == verification.Id && db.Users.Any(user => user.Id == item.UserId && user.State == "active"), cancellationToken);
        if (!pending)
        {
            return false;
        }

        return await email.SendVerificationAsync(
            verification.Email,
            prepared.Code,
            verification.ExpiresAt,
            cancellationToken);
    }

    public async Task ProcessResendAsync(
        string address,
        PreparedVerification prepared,
        CancellationToken cancellationToken)
    {
        EmailVerification next;

        await using (var transaction = await db.Database.BeginTransactionAsync(cancellationToken))
        {
            int active = await PendingAccounts(address).ExecuteUpdateAsync(
                setters => setters.SetProperty(user => user.Version, Guid.NewGuid()),
                cancellationToken);

            if (active == 0)
            {
                return;
            }

            var userId = await db.Users
                .Where(user => user.Email == address)
                .Select(user => user.Id)
                .SingleAsync(cancellationToken);

            var previous = await db.EmailVerifications
                .SingleOrDefaultAsync(verification => verification.UserId == userId, cancellationToken);

            var now = DateTimeOffset.UtcNow;

            if (previous is not null && !CanResend(previous, now))
            {
                return;
            }

            next = NewVerification(userId, address, prepared);

            if (previous is null)
            {
                db.EmailVerifications.Add(next);
            }
            else
            {
                if (previous.SendWindowStartedAt > now.AddHours(-1))
                {
                    next.SendWindowStartedAt = previous.SendWindowStartedAt;
                    next.SendCount = previous.SendCount + 1;
                }

                db.EmailVerifications.Update(next);
            }

            await db.SaveChangesAsync(cancellationToken);
            await transaction.CommitAsync(cancellationToken);
        }

        await DeliverAsync(next, prepared, cancellationToken);
    }

    public async Task<Outcome<bool>> ConfirmAsync(
        EmailVerificationRequest request,
        CancellationToken cancellationToken)
    {
        var address = request.Email!.ToLowerInvariant();
        var candidate = await FindCandidateAsync(address, cancellationToken);
        var matches = await passwords.VerifyAsync(request.Code!, candidate?.CodeHash, HashPriority.Low);

        if (matches is null)
        {
            return Outcome<bool>.Fail(ServiceError.Busy);
        }

        if (candidate is null)
        {
            return Outcome<bool>.Fail(ServiceError.InvalidVerificationCode);
        }

        try
        {
            await using var transaction = await db.Database.BeginTransactionAsync(cancellationToken);

            int active = await PendingAccounts(address)
                .Where(user => user.Id == candidate.UserId)
                .ExecuteUpdateAsync(
                    setters => setters.SetProperty(user => user.Version, Guid.NewGuid()),
                    cancellationToken);

            if (active == 0)
            {
                return Outcome<bool>.Fail(ServiceError.InvalidVerificationCode);
            }

            // Capture after acquiring the user row: expiry must not use transaction-start time.
            var now = DateTimeOffset.UtcNow;
            var eligible = db.EmailVerifications.Where(verification =>
                verification.UserId == candidate.UserId &&
                verification.Id == candidate.Id &&
                verification.Email == address &&
                verification.ExpiresAt > now &&
                verification.FailedAttempts < MaxAttempts);

            if (matches != true)
            {
                await eligible.ExecuteUpdateAsync(
                    setters => setters.SetProperty(
                        verification => verification.FailedAttempts,
                        verification => verification.FailedAttempts + 1),
                    cancellationToken);

                // Failed attempts must survive a rejected confirmation.
                await transaction.CommitAsync(cancellationToken);
                return Outcome<bool>.Fail(ServiceError.InvalidVerificationCode);
            }

            if (await eligible.ExecuteDeleteAsync(cancellationToken) == 0)
            {
                return Outcome<bool>.Fail(ServiceError.InvalidVerificationCode);
            }

            await db.Users
                .Where(user => user.Id == candidate.UserId)
                .ExecuteUpdateAsync(setters => setters
                    .SetProperty(user => user.EmailVerified, true)
                    .SetProperty(user => user.ActivationPending, false)
                    .SetProperty(user => user.UpdatedAt, DateTimeOffset.UtcNow), cancellationToken);

            await transaction.CommitAsync(cancellationToken);
            return Outcome<bool>.Success(true);
        }
        catch (Exception error) when (DatabaseFailures.IsConcurrency(error))
        {
            return Outcome<bool>.Fail(ServiceError.Busy);
        }
    }

    private IQueryable<User> PendingAccounts(string address) => db.Users.Where(user =>
        user.Email == address && user.State == "active" && !user.EmailVerified);

    private Task<EmailVerification?> FindCandidateAsync(string address, CancellationToken cancellationToken)
    {
        return db.EmailVerifications
            .Where(verification =>
                verification.Email == address &&
                verification.ExpiresAt > DateTimeOffset.UtcNow &&
                verification.FailedAttempts < MaxAttempts)
            .Where(verification => db.Users.Any(user =>
                user.Id == verification.UserId &&
                user.Email == verification.Email &&
                user.State == "active" &&
                !user.EmailVerified))
            .SingleOrDefaultAsync(cancellationToken);
    }

    private static bool CanResend(EmailVerification verification, DateTimeOffset now)
    {
        bool cooldownElapsed = verification.NextSendAt <= now;
        bool windowExpired = verification.SendWindowStartedAt <= now.AddHours(-1);
        bool belowSendLimit = verification.SendCount < MaxSendsPerHour;

        return cooldownElapsed && (windowExpired || belowSendLimit);
    }
}
