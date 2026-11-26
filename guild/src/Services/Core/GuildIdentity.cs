// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.


using Binguschat.Guild.Models;

namespace Binguschat.Guild.Services.Core;

/// <summary>
/// The guild's persisted identity and public admission policy, loaded at startup before HTTP serving begins.
/// A single instance serves the guild, so updates after commit keep it current.
/// </summary>
public sealed class GuildIdentity
{
    private readonly Lock gate = new();
    private volatile string membershipMode = MembershipModes.InviteOnly;
    private long modeSequence;

    public string Origin { get; private set; } = "";
    public Guid GuildId { get; private set; }

    public string MembershipMode => membershipMode;

    /// <summary>Applies a committed mode change unless a later one, by event sequence, was already applied.</summary>
    public void SetMembershipMode(string mode, long sequence)
    {
        lock (gate)
        {
            if (sequence > modeSequence)
            {
                membershipMode = mode;
                modeSequence = sequence;
            }
        }
    }

    internal void Initialize(string origin, Guid guildId, string membershipMode)
    {
        Origin = origin;
        GuildId = guildId;
        this.membershipMode = membershipMode;
    }
}
