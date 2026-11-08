// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

namespace Binguschat.Id.Models.Responses;

/// <summary>Portable account data; deliberately excludes credential material and internal job records.</summary>
public sealed record AccountDataExportResponse(
    int FormatVersion, DateTimeOffset GeneratedAt, ExportAccountResponse Account,
    IReadOnlyList<SessionResponse> Sessions, byte[]? AvatarWebp);
