// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

namespace Binguschat.Guild.Configuration;

public sealed class EventOptions : ConfigSection
{
    // How long delivered events stay available for resuming. Clients that were away longer refetch a snapshot.
    public int RetentionHours { get; set; } = 24;
}
