// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Buffers;
using System.Text;

namespace Binguschat.Guild.Models;

public static class InputRules
{
    public static bool IsCanonicalOrigin(string? value)
    {
        if (value is null || value.Length > 512 || !value.All(char.IsAscii) ||
            !Uri.TryCreate(value, UriKind.Absolute, out var uri))
        {
            return false;
        }

        if (uri.Scheme != "https" || uri.Host.Length == 0 || uri.Host.EndsWith('.') ||
            uri.Port is < 1 or > 65535 || Uri.CheckHostName(uri.Host.Trim('[', ']')) == UriHostNameType.Unknown)
        {
            return false;
        }

        if (uri.HostNameType == UriHostNameType.Dns &&
            (uri.Host.Length > 253 || uri.Host.Split('.').Any(label =>
                label.Length is 0 or > 63 || !char.IsAsciiLetterOrDigit(label[0]) ||
                !char.IsAsciiLetterOrDigit(label[^1]) ||
                !label.All(character => char.IsAsciiLetterOrDigit(character) || character == '-'))))
        {
            return false;
        }

        var host = uri.Host.ToLowerInvariant();
        var port = uri.IsDefaultPort ? "" : $":{uri.Port}";
        return value == $"https://{host}{port}";
    }

    public static bool ValidUnicode(string value)
    {
        var remaining = value.AsSpan();

        while (!remaining.IsEmpty)
        {
            if (Rune.DecodeFromUtf16(remaining, out _, out var consumed) != OperationStatus.Done)
            {
                return false;
            }

            remaining = remaining[consumed..];
        }

        return true;
    }

    public static int Length(string value) => value.EnumerateRunes().Count();

}
