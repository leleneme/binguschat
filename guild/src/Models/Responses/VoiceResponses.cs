// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

namespace Binguschat.Guild.Models.Responses;

/// <summary>What a client needs to connect to a voice channel's room.</summary>
public sealed record VoiceJoinResponse(string Url, string Token, DateTimeOffset ExpiresAt);
