// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

namespace Binguschat.Guild.Models;

public static class EmojiRules
{
    public const int MinNameLength = 2;
    public const int MaxNameLength = 32;

    // Reactions with a custom emoji are stored and sent as this prefix followed by the emoji's ID.
    public const string ReactionPrefix = "custom:";

    public static bool IsValidName(string? name) =>
        name is { Length: >= MinNameLength and <= MaxNameLength } &&
        name.All(character => character is >= 'a' and <= 'z' or >= 'A' and <= 'Z' or >= '0' and <= '9' or '_');

    /// <summary>The emoji ID in a custom reaction key, or null if the key is not one.</summary>
    public static Guid? ParseReaction(string? key) =>
        key is not null && key.StartsWith(ReactionPrefix, StringComparison.Ordinal) &&
        Guid.TryParseExact(key.AsSpan(ReactionPrefix.Length), "D", out var id) && key == ReactionPrefix + id.ToString("D")
            ? id
            : null;
}
