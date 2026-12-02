// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

namespace Binguschat.Id.Models.Responses;

public sealed record ExportAccountResponse(
    Guid Id, string Issuer, string Username, string DisplayName, string Bio, string? Avatar,
    long ProfileVersion, string? Email, bool EmailVerified, bool ActivationPending,
    string? PendingEmail, DateTimeOffset CreatedAt, DateTimeOffset UpdatedAt,
    DateTimeOffset? UsernameChangedAt);
