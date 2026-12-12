// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Guild.Models;

namespace Binguschat.Guild.Database.Models;

public sealed class GuildSettings
{
    public int Id { get; set; } = 1;
    public Guid GuildId { get; set; } = Guid.NewGuid();
    public string Origin { get; set; } = "";
    public string Name { get; set; } = "";
    public Guid? OwnerMemberId { get; set; }
    public string? IconHash { get; set; }
    public string MembershipMode { get; set; } = MembershipModes.InviteOnly;
    public DateTimeOffset CreatedAt { get; set; } = DateTimeOffset.UtcNow;
    public DateTimeOffset UpdatedAt { get; set; } = DateTimeOffset.UtcNow;
    public Guid Version { get; set; } = Guid.NewGuid();
}
