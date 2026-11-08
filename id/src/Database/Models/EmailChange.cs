// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

namespace Binguschat.Id.Database.Models;

public sealed class EmailChange
{
    public Guid UserId { get; set; }
    public string Email { get; set; } = "";
    public byte[] SecretHash { get; set; } = [];
    public long SecurityGeneration { get; set; }
    public DateTimeOffset ExpiresAt { get; set; }
}
