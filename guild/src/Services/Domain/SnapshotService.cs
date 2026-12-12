// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Data;
using System.Globalization;
using Binguschat.Guild.Database;
using Binguschat.Guild.Models;
using Binguschat.Guild.Models.Responses;
using Microsoft.EntityFrameworkCore;

namespace Binguschat.Guild.Services.Domain;

public sealed class SnapshotService(
    GuildDbContext db, GuildService guild, MemberService members, ChannelService channels, RoleService roles, EmojiService emojis)
{
    /// <summary>
    /// Reads the snapshot in one repeatable-read transaction, so every part and the cursor come from the same
    /// database state. Writes commit in event order, so that state contains exactly the events up to the cursor.
    /// </summary>
    public async Task<Outcome<SnapshotResponse>> GetAsync(Guid memberId, CancellationToken cancellationToken)
    {
        await using var transaction = await db.Database.BeginTransactionAsync(IsolationLevel.RepeatableRead, cancellationToken);

        long cursor = await db.EventHeads.Select(head => head.LastSequence).SingleAsync(cancellationToken);
        var self = await members.GetSelfAsync(memberId, cancellationToken);

        if (self is null)
        {
            return Outcome<SnapshotResponse>.Fail(GuildSessionService.InvalidSession);
        }

        var visible = await channels.ListAsync(memberId, cancellationToken);

        if (visible.Failure is { } failure)
        {
            return Outcome<SnapshotResponse>.Fail(failure);
        }

        var snapshot = new SnapshotResponse(
            cursor.ToString(CultureInfo.InvariantCulture),
            await guild.GetAsync(cancellationToken),
            self,
            visible.Value!,
            await roles.ListAsync(cancellationToken),
            await emojis.ListAsync(cancellationToken));

        await transaction.CommitAsync(cancellationToken);
        return Outcome<SnapshotResponse>.Success(snapshot);
    }
}
