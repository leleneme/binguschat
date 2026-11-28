// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

namespace Binguschat.Guild.Database.Models;

/// <summary>
/// A guild role. Higher <see cref="Position"/> ranks higher; the everyone role has position 0 and the
/// guild's ID as its own. Each permission is its own column, so adding one is an ordinary migration.
/// </summary>
public sealed class Role
{
    public Guid Id { get; set; } = Guid.NewGuid();
    public string Name { get; set; } = "";
    // 0xRRGGBB; 0 means no color.
    public int Color { get; set; }
    public int Position { get; set; }

    public bool ManageGuild { get; set; }
    public bool ManageRoles { get; set; }
    public bool ManageInvites { get; set; }
    public bool KickMembers { get; set; }
    public bool BanMembers { get; set; }
    public bool ManageChannels { get; set; }
    public bool ModerateVoice { get; set; }

    // Channel permissions: these guild-wide values are what channels inherit unless overridden.
    public bool ViewChannel { get; set; }
    public bool ReadHistory { get; set; }
    public bool SendMessages { get; set; }
    public bool ManageMessages { get; set; }
    public bool Connect { get; set; }
    public bool Speak { get; set; }
    public bool Video { get; set; }
    public bool Stream { get; set; }

    public DateTimeOffset CreatedAt { get; set; } = DateTimeOffset.UtcNow;
    public DateTimeOffset UpdatedAt { get; set; } = DateTimeOffset.UtcNow;
}
