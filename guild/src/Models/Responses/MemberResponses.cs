// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

namespace Binguschat.Guild.Models.Responses;

public sealed record MemberResponse(
    Guid Id,
    string Issuer,
    Guid Subject,
    string? Username,
    string? DisplayName,
    string? Bio,
    string? Avatar,
    long ProfileVersion,
    DateTimeOffset? JoinedAt,
    bool IsOwner,
    IReadOnlyList<Guid> RoleIds);

/// <summary>The current member, with their effective permissions and rank.</summary>
public sealed record SelfResponse(MemberResponse Member, PermissionSet Permissions, int TopRolePosition);

public sealed record RoleResponse(Guid Id, string Name, int Color, int Position, bool IsEveryone, PermissionSet Permissions);

public sealed record BanResponse(
    Guid MemberId, string? Username, string? DisplayName, string? Reason, Guid? CreatedByMemberId, DateTimeOffset CreatedAt);

public sealed record GuildResponse(Guid GuildId, string Origin, string Name, string MembershipMode, Guid? OwnerMemberId);
