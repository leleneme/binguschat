// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.


namespace Binguschat.Guild.Models.Responses;

public sealed record DiscoveryResponse(
    string Origin,
    Guid GuildId,
    int ProtocolVersion,
    string Membership,
    int IdentityFreshnessDays,
    int IdentityGraceDays);
