// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

namespace Binguschat.Guild.Models.Responses;

public sealed record InviteResponse(Guid Id, Guid? CreatedByMemberId, int RemainingUses, DateTimeOffset CreatedAt, DateTimeOffset ExpiresAt);

/// <summary>An invite as the local operator sees it: usable or not, with its revocation time.</summary>
public sealed record OperatorInviteResponse(
    Guid Id, Guid? CreatedByMemberId, int RemainingUses, DateTimeOffset CreatedAt, DateTimeOffset ExpiresAt, DateTimeOffset? RevokedAt);

/// <summary>A new invite. The secret appears only in this response.</summary>
public sealed record CreatedInviteResponse(string Invite, Guid Id, int RemainingUses, DateTimeOffset ExpiresAt)
{
    public override string ToString() => "CreatedInviteResponse[credentials redacted]";
}
