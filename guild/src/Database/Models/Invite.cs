// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

namespace Binguschat.Guild.Database.Models;

public sealed class Invite
{
    public Guid Id { get; set; } = Guid.NewGuid();
    public byte[] SecretHash { get; set; } = [];
    public Guid? CreatedByMemberId { get; set; }
    public int RemainingUses { get; set; } = 1;
    public DateTimeOffset CreatedAt { get; set; } = DateTimeOffset.UtcNow;
    public DateTimeOffset ExpiresAt { get; set; }
    public DateTimeOffset? RevokedAt { get; set; }
}
