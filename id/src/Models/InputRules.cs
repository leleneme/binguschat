// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Buffers;
using System.Text;
using System.Text.RegularExpressions;
using Binguschat.Id.Services.Core;
using FluentValidation;

namespace Binguschat.Id.Models;

public static partial class InputRules
{
    [GeneratedRegex("\\A[A-Za-z0-9_]{2,32}\\z")]
    public static partial Regex Username();

    [GeneratedRegex("\\A[A-Za-z0-9_-]{43}\\z")]
    public static partial Regex Invite();

    [GeneratedRegex("\\A[0-9]{8}\\z")]
    public static partial Regex Code();

    public static IRuleBuilderOptions<T, string?> Mailbox<T>(this IRuleBuilder<T, string?> rule) => rule
        .Must(EmailAddresses.IsValid)
        .WithMessage("must be a single ASCII mailbox address");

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

    public static bool IsLogin(string value) => value.Contains('@')
        ? EmailAddresses.IsValid(value)
        : Username().IsMatch(value);
}
