// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

namespace Binguschat.Guild.Models.Responses;

/// <summary>
/// A channel as the caller sees it: their own effective permissions in it, and the role overrides
/// when they can manage channels.
/// </summary>
public sealed record ChannelResponse(
    Guid Id,
    string Name,
    string? Topic,
    string Type,
    int Position,
    int SlowmodeSeconds,
    ChannelPermissions Permissions,
    IReadOnlyList<ChannelOverrideResponse>? Overrides);

public sealed record ChannelOverrideResponse(
    Guid RoleId,
    bool? ViewChannel,
    bool? ReadHistory,
    bool? SendMessages,
    bool? ManageMessages,
    bool? Connect,
    bool? Speak,
    bool? Video,
    bool? Stream);
