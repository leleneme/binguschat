// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

namespace Binguschat.Guild.Models.Responses;

/// <summary>A member who is not offline, as in the <c>presence</c> frame.</summary>
public sealed record PresenceResponse(Guid MemberId, string Status);

/// <summary>How long the reported status holds; report again before it runs out.</summary>
public sealed record PresenceLeaseResponse(int LeaseSeconds);
