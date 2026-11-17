// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Guild.Configuration;
using Binguschat.Guild.Database.Models;

namespace Binguschat.Guild.Services.Domain;

/// <summary>Guild session timing rules (ID spec §6–7, guild spec §3).</summary>
public sealed class SessionDeadlines(AppConfig config)
{
    public static readonly TimeSpan Idle = TimeSpan.FromDays(30);
    public static readonly TimeSpan Freshness = TimeSpan.FromDays(30);

    // How long after the hard deadline an owned session may still be recovered through revalidation.
    public static readonly TimeSpan Recovery = TimeSpan.FromDays(7);

    // Ordinary requests renew inactivity at most this often, to avoid a database write per request.
    public static readonly TimeSpan ActivityResolution = TimeSpan.FromHours(1);

    public TimeSpan Grace => TimeSpan.FromDays(config.Sessions.IdentityGraceDays);

    public DateTimeOffset RevalidateAt(DateTimeOffset identityVerifiedAt) => identityVerifiedAt + Freshness;

    public DateTimeOffset HardExpiresAt(DateTimeOffset identityVerifiedAt) => RevalidateAt(identityVerifiedAt) + Grace;

    public DateTimeOffset RecoverableUntil(DateTimeOffset identityVerifiedAt) => HardExpiresAt(identityVerifiedAt) + Recovery;

    public Models.Responses.GuildSessionResponse Describe(GuildSession session, string? token, DateTimeOffset now) => new(
        token, session.Id, session.MemberId, session.IdleExpiresAt,
        RevalidateAt(session.IdentityVerifiedAt), HardExpiresAt(session.IdentityVerifiedAt),
        now >= RevalidateAt(session.IdentityVerifiedAt));
}
