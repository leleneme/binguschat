// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Guild.Models.Responses;

namespace Binguschat.Guild.Http;

public sealed record ApiFailure(
    int Status, string Code, string Message, IReadOnlyList<ValidationIssue>? Details = null, int? RetryAfter = null);
