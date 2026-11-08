// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

namespace Binguschat.Id.Models.Responses;

public sealed record CreatedInviteResponse(Guid Id, string Code, int RemainingUses, DateTimeOffset ExpiresAt)
{
    public override string ToString() => "CreatedInviteResponse[credentials redacted]";
}
