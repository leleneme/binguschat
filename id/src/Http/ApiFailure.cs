// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Id.Models.Responses;

namespace Binguschat.Id.Http;

public sealed record ApiFailure(
    int Status,
    string Code,
    string Message,
    IReadOnlyList<ValidationIssue>? Details = null,
    int? RetryAfter = null)
{
    public static ApiFailure Busy => new(
        503,
        "service_busy",
        "Server is busy; try again shortly",
        RetryAfter: 1);

    public static ApiFailure InvalidCredentials => new(
        401,
        "invalid_credentials",
        "Invalid login or password");
}
