// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Text.Json;
using System.Text.Json.Serialization;

namespace Binguschat.Guild.Services.Core;

/// <summary>JSON options for untrusted signed documents: no duplicate keys, no coercion, shallow nesting.</summary>
internal static class StrictJson
{
    // Unknown members are ignored, so issuers can add fields without breaking guilds.
    public static readonly JsonSerializerOptions Extensible = Create(JsonUnmappedMemberHandling.Skip);

    // Unknown members are rejected, for structures where an unexpected field changes meaning.
    public static readonly JsonSerializerOptions Exact = Create(JsonUnmappedMemberHandling.Disallow);

    private static JsonSerializerOptions Create(JsonUnmappedMemberHandling unmapped) => new()
    {
        PropertyNamingPolicy = JsonNamingPolicy.SnakeCaseLower,
        PropertyNameCaseInsensitive = false,
        UnmappedMemberHandling = unmapped,
        NumberHandling = JsonNumberHandling.Strict,
        AllowDuplicateProperties = false,
        MaxDepth = 8
    };
}
