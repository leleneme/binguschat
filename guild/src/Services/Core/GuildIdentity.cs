// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.


namespace Binguschat.Guild.Services.Core;

/// <summary>The guild's persisted identity, loaded once at startup before HTTP serving begins.</summary>
public sealed class GuildIdentity
{
    public string Origin { get; private set; } = "";
    public Guid GuildId { get; private set; }

    internal void Initialize(string origin, Guid guildId)
    {
        Origin = origin;
        GuildId = guildId;
    }
}
