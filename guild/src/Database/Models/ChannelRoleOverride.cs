// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

namespace Binguschat.Guild.Database.Models;

/// <summary>
/// A role's permissions in one channel. Null inherits the role's guild-wide value; a row with every
/// value null is deleted, so channels without overrides have no rows.
/// </summary>
public sealed class ChannelRoleOverride
{
    public Guid ChannelId { get; set; }
    public Guid RoleId { get; set; }

    public bool? ViewChannel { get; set; }
    public bool? ReadHistory { get; set; }
    public bool? SendMessages { get; set; }
    public bool? ManageMessages { get; set; }
    public bool? Connect { get; set; }
    public bool? Speak { get; set; }
    public bool? Video { get; set; }
    public bool? Stream { get; set; }
}
