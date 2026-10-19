// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

namespace Binguschat.Id.Database.Models;

public sealed class ReservedUsername
{
    public string Username { get; set; } = "";
    public DateTimeOffset ReservedAt { get; set; } = DateTimeOffset.UtcNow;
}
