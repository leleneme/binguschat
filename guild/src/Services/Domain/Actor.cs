// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Guild.Models;

namespace Binguschat.Guild.Services.Domain;

/// <summary>A member's rank: the owner, or the position of their highest role (0 when they only have everyone).</summary>
public sealed record Rank(bool IsOwner, int TopPosition)
{
    /// <summary>
    /// Strictly higher rank. Equal ranks cannot act on each other, and nobody outranks the owner,
    /// who outranks everyone else.
    /// </summary>
    public bool Outranks(Rank other) => !other.IsOwner && (IsOwner || TopPosition > other.TopPosition);

    /// <summary>Roles strictly below the actor's highest role can be edited, assigned and removed.</summary>
    public bool CanManageRole(int position) => IsOwner || position < TopPosition;
}

/// <summary>The member performing an operation, with permissions read inside its transaction.</summary>
public sealed record Actor(Guid MemberId, Rank Rank, PermissionSet Permissions);
