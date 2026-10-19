// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using MimeKit;

namespace Binguschat.Id.Services.Core;

public static class EmailAddresses
{
    public static bool IsValid(string? value)
    {
        if (value is not { Length: > 0 and <= 254 } || value.Any(character => character < 32 || character >= 127))
        {
            return false;
        }

        if (!MailboxAddress.TryParse(value, out var mailbox))
        {
            return false;
        }

        return string.IsNullOrEmpty(mailbox.Name) && mailbox.Address == value && value.Contains('@');
    }
}
