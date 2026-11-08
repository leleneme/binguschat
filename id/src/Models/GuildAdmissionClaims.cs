// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Id.Models.Responses;

namespace Binguschat.Id.Models;

internal sealed record GuildAdmissionClaims(
    string Iss,
    string Sub,
    string Aud,
    string Challenge,
    string Jti,
    long Iat,
    long Exp,
    long SecurityGeneration,
    long ProfileVersion,
    GuildProfileResponse Profile)
{
    public override string ToString() => "GuildAdmissionClaims[credentials redacted]";
}
