// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Id.Database;
using Binguschat.Id.Database.Models;
using Microsoft.EntityFrameworkCore;

namespace Binguschat.Id.Services.Domain;

public static class EmailPurpose
{
    public const string Verification = "verification";
    public const string PasswordReset = "password_reset";
    public const string EmailChange = "email_change";
}

// Per-account cooldown and hourly budget for every email the server sends on request.
// Each purpose has its own budget, so one kind of request cannot block another.
public static class EmailSendLimits
{
    public const int MaxSendsPerWindow = 5;
    public static readonly TimeSpan Cooldown = TimeSpan.FromMinutes(1);
    public static readonly TimeSpan Window = TimeSpan.FromHours(1);

    public static EmailSendLimit First(Guid userId, string purpose, DateTimeOffset now) => new()
    {
        UserId = userId,
        Purpose = purpose,
        NextSendAt = now + Cooldown,
        WindowStartedAt = now,
        SendCount = 1
    };

    // Stages the change on the context; the caller saves it in the same transaction.
    // Callers must hold the user's row lock so concurrent requests for one account serialize.
    public static async Task<bool> TryConsumeAsync(
        IdDbContext db, Guid userId, string purpose, DateTimeOffset now, CancellationToken cancellationToken)
    {
        var limit = await db.EmailSendLimits.SingleOrDefaultAsync(
            item => item.UserId == userId && item.Purpose == purpose, cancellationToken);

        if (limit is null)
        {
            db.EmailSendLimits.Add(First(userId, purpose, now));
            return true;
        }

        if (limit.NextSendAt > now)
        {
            return false;
        }

        if (limit.WindowStartedAt <= now - Window)
        {
            limit.WindowStartedAt = now;
            limit.SendCount = 1;
        }
        else if (limit.SendCount >= MaxSendsPerWindow)
        {
            return false;
        }
        else
        {
            limit.SendCount++;
        }

        limit.NextSendAt = now + Cooldown;
        db.EmailSendLimits.Update(limit);
        return true;
    }
}
