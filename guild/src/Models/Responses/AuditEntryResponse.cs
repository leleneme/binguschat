// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

namespace Binguschat.Guild.Models.Responses;

/// <summary>
/// One audit entry. Names are current: null when the member never proved an identity, or when the
/// role or channel no longer exists.
/// </summary>
public sealed record AuditEntryResponse(
    Guid Id,
    string Action,
    Guid? ActorMemberId,
    string? ActorName,
    Guid? TargetMemberId,
    string? TargetMemberName,
    Guid? TargetRoleId,
    string? TargetRoleName,
    Guid? TargetChannelId,
    string? TargetChannelName,
    DateTimeOffset CreatedAt);
