// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

namespace Binguschat.Guild.Models.Responses;

/// <summary>Deadlines for a guild session. `Token` is present only when a new secret was issued.</summary>
public sealed record GuildSessionResponse(
    string? Token,
    Guid SessionId,
    Guid MemberId,
    DateTimeOffset IdleExpiresAt,
    DateTimeOffset IdentityRevalidateAt,
    DateTimeOffset IdentityHardExpiresAt,
    bool RevalidationDue)
{
    public override string ToString() => "GuildSessionResponse[credentials redacted]";
}
