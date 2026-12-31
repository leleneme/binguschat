// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

namespace Binguschat.Guild.Database.Models;

/// <summary>What a link's page said about itself, kept so that sharing the link again does not ask its site again.</summary>
public sealed class LinkPreview
{
    // SHA-256 of the canonical URL, in lowercase hex.
    public string Key { get; set; } = "";

    // An embed as JSON; null when the page has no preview or could not be read.
    public string? Data { get; set; }

    public DateTimeOffset ExpiresAt { get; set; }
}
