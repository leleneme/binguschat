// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Globalization;
using System.Text;

namespace Binguschat.Guild.Models;

public static class MessageReactionRules
{
    // UTF-16 code units: enough for the longest emoji sequences (tag flags, families with skin tones).
    public const int MaxEmojiLength = 32;

    // Also fits the key of a custom emoji.
    public const int MaxStoredEmojiLength = 64;

    public const int MaxEmojisPerMessage = 20;

    private const int Keycap = 0x20E3;

    /// <summary>
    /// One grapheme that is an emoji: it has a symbol in it (pictographs, flags' regional indicators) or is a
    /// keycap. Letters, digits, spaces and controls alone are refused.
    /// </summary>
    public static bool IsEmoji(string? value)
    {
        if (value is null || value.Length is 0 or > MaxEmojiLength || !InputRules.ValidUnicode(value) ||
            StringInfo.GetNextTextElementLength(value) != value.Length)
        {
            return false;
        }

        bool symbol = false;

        foreach (var rune in value.EnumerateRunes())
        {
            var category = Rune.GetUnicodeCategory(rune);

            if (category is UnicodeCategory.Control or UnicodeCategory.SpaceSeparator or UnicodeCategory.LineSeparator or
                UnicodeCategory.ParagraphSeparator)
            {
                return false;
            }

            symbol |= category == UnicodeCategory.OtherSymbol || rune.Value == Keycap;
        }

        return symbol;
    }
}
