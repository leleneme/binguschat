// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

namespace Binguschat.Guild.Models.Responses;

public sealed record RevokedSessionsResponse(int Revoked);

public sealed record OperatorChannelResponse(Guid Id, string Name, string? Topic, string Type, int Position, int SlowmodeSeconds);

public sealed record DeletedChannelResponse(Guid Id, string Name, DateTimeOffset DeletedAt, DateTimeOffset? PurgeRequestedAt, int Messages);

/// <summary>The configured issuer policy (read from the configuration file) and members per issuer.</summary>
public sealed record IssuerPolicyResponse(
    string Mode,
    IReadOnlyList<string> Allowed,
    IReadOnlyList<string> Blocked,
    IReadOnlyList<string> PrivateOrigins,
    IReadOnlyList<string> PrivateNetworks,
    IReadOnlyList<PinnedIssuerResponse> Pinned,
    IReadOnlyList<IssuerMembersResponse> Members);

public sealed record PinnedIssuerResponse(string Origin, IReadOnlyList<string> Keys);

public sealed record IssuerMembersResponse(string Issuer, bool Trusted, int ActiveMembers);

public sealed record DiagnosticsResponse(
    int ActiveMembers,
    int LiveSessions,
    int OpenConnections,
    long EventHead,
    long DeliveredCursor,
    int RetainedEvents,
    int Channels,
    int DeletedChannels,
    int Messages,
    int Attachments,
    long AttachmentBytes,
    int PendingAttachments);
