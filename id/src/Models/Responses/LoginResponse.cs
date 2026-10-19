// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

namespace Binguschat.Id.Models.Responses;

/// <summary>A newly created ID session.</summary>
/// <param name="SessionId">Public session identifier.</param>
/// <param name="Token">Secret bearer credential, returned only once.</param>
/// <param name="ExpiresAt">The initial inactivity deadline in UTC.</param>
public sealed record LoginResponse(Guid SessionId, string Token, DateTimeOffset ExpiresAt)
{
    public override string ToString() => "LoginResponse[credentials redacted]";
}
