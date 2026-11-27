// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Id.Configuration;
using Binguschat.Id.Database;
using Binguschat.Id.Models;
using Binguschat.Id.Models.Responses;
using Microsoft.EntityFrameworkCore;

namespace Binguschat.Id.Services.Domain;

public sealed class PublicProfileService(IdDbContext db, AppConfig config)
{
    public async Task<Outcome<PublicProfileResponse>> GetAsync(Guid userId, CancellationToken cancellationToken)
    {
        var user = await db.Users
            .AsNoTracking()
            .Where(account => account.Id == userId && account.State == "active")
            .SingleOrDefaultAsync(cancellationToken);

        if (user is null)
        {
            return Outcome<PublicProfileResponse>.Fail(ServiceError.UserNotFound);
        }

        var avatar = user.AvatarBlob is null
            ? null
            : $"{config.Issuer}/avatars/{Path.GetFileName(user.AvatarBlob)}";

        return Outcome<PublicProfileResponse>.Success(new PublicProfileResponse(
            user.Id, config.Issuer, user.Username!, user.DisplayName!, user.Bio, avatar, user.ProfileVersion));
    }
}
