// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

namespace Binguschat.Guild.Configuration;

public sealed class RetentionOptions : ConfigSection
{
    // Moderation audit entries are kept this long, independently of messages.
    public int AuditDays { get; set; } = 180;
}
