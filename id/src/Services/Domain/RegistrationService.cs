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

public sealed class RegistrationService(
    IdDbContext db,
    AppConfig config,
    PasswordHasher passwords,
    EmailVerificationService verifications,
    UsernameReservations reservations)
{
    public async Task<Outcome<RegistrationResponse>> RegisterAsync(
        RegistrationRequest request,
        CancellationToken cancellationToken)
    {
        if (config.Registration.Mode == "closed")
        {
            return Outcome<RegistrationResponse>.Fail(ServiceError.RegistrationClosed);
        }

        if (config.Registration.Mode == "invite_only" && request.Invite is null)
        {
            return Outcome<RegistrationResponse>.Fail(ServiceError.InvalidInvite);
        }

        if (request.Email is not null && !config.Smtp.Enabled)
        {
            return Outcome<RegistrationResponse>.Fail(ServiceError.EmailUnavailable);
        }

        var passwordHash = await passwords.HashAsync(request.Password!, HashPriority.Low);

        if (passwordHash is null)
        {
            return Outcome<RegistrationResponse>.Fail(ServiceError.Busy);
        }

        var prepared = request.Email is null ? null : await verifications.PrepareAsync();

        if (request.Email is not null && prepared is null)
        {
            return Outcome<RegistrationResponse>.Fail(ServiceError.Busy);
        }

        var username = request.Username!.ToLowerInvariant();
        var recoveryCode = Secrets.Generate();

        var user = new User
        {
            Username = username,
            DisplayName = username,
            PasswordHash = passwordHash,
            Email = request.Email?.ToLowerInvariant(),

            // Without an email there is nothing to verify: the account is active at once.
            ActivationPending = request.Email is not null,
            RecoveryCodeHash = Secrets.Hash(recoveryCode)
        };

        var verification = prepared is null ? null : EmailVerificationService.NewVerification(user.Id, user.Email!, prepared);

        try
        {
            // Serializable isolation also protects the separate username reservation table.
            await using var transaction = await db.Database.BeginTransactionAsync(
                IsolationLevel.Serializable,
                cancellationToken);

            if (await IsAccountUnavailableAsync(user, cancellationToken))
            {
                return Outcome<RegistrationResponse>.Fail(ServiceError.RegistrationConflict);
            }

            if (request.Invite is not null && !await TryConsumeInviteAsync(request.Invite, cancellationToken))
            {
                return Outcome<RegistrationResponse>.Fail(ServiceError.InvalidInvite);
            }

            db.Users.Add(user);

            if (verification is not null)
            {
                db.EmailVerifications.Add(verification);
                db.EmailSendLimits.Add(EmailSendLimits.First(user.Id, EmailPurpose.Verification, verification.CreatedAt));
            }

            await db.SaveChangesAsync(cancellationToken);
            await transaction.CommitAsync(cancellationToken);
        }
        catch (Exception error) when (DatabaseFailures.IsUnique(error))
        {
            return Outcome<RegistrationResponse>.Fail(ServiceError.RegistrationConflict);
        }
        catch (Exception error) when (DatabaseFailures.IsConcurrency(error))
        {
            return Outcome<RegistrationResponse>.Fail(ServiceError.Busy);
        }

        bool sent = verification is not null && await verifications.DeliverAsync(verification, prepared!, cancellationToken);

        var account = new AccountResponse(
            user.Id,
            config.Issuer,
            user.Username!,
            user.DisplayName!,
            user.ProfileVersion);

        var response = new RegistrationResponse(account, recoveryCode, verification is not null, sent);
        return Outcome<RegistrationResponse>.Success(response);
    }

    private async Task<bool> IsAccountUnavailableAsync(User account, CancellationToken cancellationToken)
    {
        bool reserved = await reservations.IsReservedAsync(account.Username!, DateTimeOffset.UtcNow, cancellationToken);

        if (reserved)
        {
            return true;
        }

        if (account.Email is null)
        {
            return await db.Users.AnyAsync(user => user.Username == account.Username, cancellationToken);
        }

        if (await db.EmailChanges.AnyAsync(change =>
            change.Email == account.Email && change.ExpiresAt > DateTimeOffset.UtcNow, cancellationToken))
        {
            return true;
        }

        return await db.Users.AnyAsync(user =>
            user.Username == account.Username ||
            user.Email == account.Email, cancellationToken);
    }

    private async Task<bool> TryConsumeInviteAsync(string code, CancellationToken cancellationToken)
    {
        var secretHash = Secrets.Hash(code);
        var invitations = db.Invites.Where(invite => invite.SecretHash.SequenceEqual(secretHash));

        int consumed = await invitations
            .Where(invite =>
                invite.RemainingUses > 0 &&
                invite.ExpiresAt > DateTimeOffset.UtcNow &&
                invite.RevokedAt == null)
            .ExecuteUpdateAsync(
                setters => setters.SetProperty(invite => invite.RemainingUses, invite => invite.RemainingUses - 1),
                cancellationToken);

        if (consumed == 0)
        {
            return false;
        }

        // The update may have waited on another transaction; recheck expiry after the lock.
        var now = DateTimeOffset.UtcNow;

        return await invitations.AnyAsync(invite =>
            invite.ExpiresAt > now && invite.RevokedAt == null, cancellationToken);
    }
}
