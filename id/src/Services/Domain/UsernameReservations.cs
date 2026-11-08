// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Id.Database;
using Binguschat.Id.Database.Models;
using Microsoft.EntityFrameworkCore;

namespace Binguschat.Id.Services.Domain;

public sealed class UsernameReservations(IdDbContext db)
{
    // Call inside a serializable transaction, alongside the account mutation.
    public async Task<bool> IsReservedAsync(string username, DateTimeOffset now, CancellationToken cancellationToken)
    {
        var reservation = await db.ReservedUsernames.SingleOrDefaultAsync(item => item.Username == username, cancellationToken);
        if (reservation is null)
        {
            return false;
        }

        if (reservation.ReservedAt.AddMonths(3) > now)
        {
            return true;
        }

        await db.ReservedUsernames.Where(item => item.Username == username).ExecuteDeleteAsync(cancellationToken);
        return false;
    }

    public async Task ReserveAsync(string username, DateTimeOffset now, CancellationToken cancellationToken)
    {
        // A previously expired reservation may still exist for this owned name.
        await db.ReservedUsernames.Where(item => item.Username == username).ExecuteDeleteAsync(cancellationToken);
        db.ReservedUsernames.Add(new ReservedUsername { Username = username, ReservedAt = now });
        await db.SaveChangesAsync(cancellationToken);
    }
}
