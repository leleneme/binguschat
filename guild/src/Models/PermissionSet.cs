// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Guild.Database.Models;

namespace Binguschat.Guild.Models;

/// <summary>
/// Guild permissions, one flag per role column. Adding a permission means a column on
/// <see cref="Role"/> plus a line in each member below.
/// </summary>
public sealed record PermissionSet(bool ManageGuild, bool ManageRoles, bool ManageInvites, bool KickMembers, bool BanMembers)
{
    public static readonly PermissionSet None = new(false, false, false, false, false);
    public static readonly PermissionSet All = new(true, true, true, true, true);

    public static PermissionSet Of(Role role) =>
        new(role.ManageGuild, role.ManageRoles, role.ManageInvites, role.KickMembers, role.BanMembers);

    public PermissionSet Union(PermissionSet other) => new(
        ManageGuild || other.ManageGuild,
        ManageRoles || other.ManageRoles,
        ManageInvites || other.ManageInvites,
        KickMembers || other.KickMembers,
        BanMembers || other.BanMembers);

    /// <summary>True when every permission <paramref name="granted"/> adds beyond <paramref name="current"/> is one this set has.</summary>
    public bool CanGrant(PermissionSet current, PermissionSet granted) =>
        (!granted.ManageGuild || current.ManageGuild || ManageGuild) &&
        (!granted.ManageRoles || current.ManageRoles || ManageRoles) &&
        (!granted.ManageInvites || current.ManageInvites || ManageInvites) &&
        (!granted.KickMembers || current.KickMembers || KickMembers) &&
        (!granted.BanMembers || current.BanMembers || BanMembers);

    public void ApplyTo(Role role)
    {
        role.ManageGuild = ManageGuild;
        role.ManageRoles = ManageRoles;
        role.ManageInvites = ManageInvites;
        role.KickMembers = KickMembers;
        role.BanMembers = BanMembers;
    }
}

/// <summary>A partial permission update: omitted (null) permissions keep their current value.</summary>
public sealed record PermissionPatch(bool? ManageGuild, bool? ManageRoles, bool? ManageInvites, bool? KickMembers, bool? BanMembers)
{
    public PermissionSet ApplyTo(PermissionSet current) => new(
        ManageGuild ?? current.ManageGuild,
        ManageRoles ?? current.ManageRoles,
        ManageInvites ?? current.ManageInvites,
        KickMembers ?? current.KickMembers,
        BanMembers ?? current.BanMembers);
}
