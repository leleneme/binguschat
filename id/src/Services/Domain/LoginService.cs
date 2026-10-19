// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Id.Database;
using Binguschat.Id.Database.Models;
using Binguschat.Id.Models;
using Binguschat.Id.Models.Requests;
using Binguschat.Id.Models.Responses;
using Binguschat.Id.Services.Core;
using Microsoft.EntityFrameworkCore;

namespace Binguschat.Id.Services.Domain;

public sealed class LoginService(IdDbContext db, PasswordHasher passwords)
{
    public async Task<Outcome<LoginResponse>> LoginAsync(
        LoginRequest request,
        CancellationToken cancellationToken)
    {
        var login = request.Login!.ToLowerInvariant();
        bool byEmail = login.Contains('@');

        var matchingUsers = db.Users.Where(user => byEmail
            ? user.Email == login && user.EmailVerified
            : user.Username == login);

        var candidate = await matchingUsers.SingleOrDefaultAsync(cancellationToken);
        var valid = await passwords.VerifyAsync(request.Password!, candidate?.PasswordHash);

        if (valid is null)
        {
            return Outcome<LoginResponse>.Fail(ServiceError.Busy);
        }

        if (valid != true || candidate is null)
        {
            return Outcome<LoginResponse>.Fail(ServiceError.InvalidCredentials);
        }

        try
        {
            await using var transaction = await db.Database.BeginTransactionAsync(cancellationToken);

            // Re-run identifier eligibility and lock the user after the expensive password check.
            int active = await matchingUsers
                .Where(user =>
                    user.Id == candidate.Id &&
                    user.State == "active" &&
                    user.PasswordHash == candidate.PasswordHash &&
                    user.SecurityGeneration == candidate.SecurityGeneration)
                .ExecuteUpdateAsync(
                    setters => setters.SetProperty(user => user.Version, Guid.NewGuid()),
                    cancellationToken);

            if (active == 0)
            {
                return Outcome<LoginResponse>.Fail(ServiceError.InvalidCredentials);
            }

            var token = Secrets.Generate();
            var now = DateTimeOffset.UtcNow;

            var session = new IdSession
            {
                UserId = candidate.Id,
                SecretHash = Secrets.Hash(token),
                CreatedAt = now,
                LastActivityAt = now,
                ExpiresAt = now.AddDays(30)
            };

            db.IdSessions.Add(session);

            await db.SaveChangesAsync(cancellationToken);
            await transaction.CommitAsync(cancellationToken);

            var response = new LoginResponse(session.Id, token, session.ExpiresAt);
            return Outcome<LoginResponse>.Success(response);
        }
        catch (Exception error) when (DatabaseFailures.IsConcurrency(error))
        {
            return Outcome<LoginResponse>.Fail(ServiceError.Busy);
        }
    }
}
