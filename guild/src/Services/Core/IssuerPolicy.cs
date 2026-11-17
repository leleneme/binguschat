// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Net;
using Binguschat.Guild.Configuration;

namespace Binguschat.Guild.Services.Core;

/// <summary>Issuer trust decisions, read from the live configuration on every call.</summary>
public sealed class IssuerPolicy(AppConfig config)
{
    private readonly IReadOnlyList<IPNetwork> privateNetworks = config.Issuers.PrivateNetworks.Select(IPNetwork.Parse).ToArray();

    public bool IsTrusted(string issuer)
    {
        var options = config.Issuers;

        if (options.Blocked.Contains(issuer, StringComparer.Ordinal))
        {
            return false;
        }

        return options.Mode == "open" || options.Allowed.Contains(issuer, StringComparer.Ordinal);
    }

    // Null when the issuer is not pinned; otherwise the only key IDs it may use.
    public IReadOnlyList<string>? PinnedKeys(string issuer) =>
        config.Issuers.Pinned.FirstOrDefault(pin => pin.Origin == issuer)?.Keys;

    public IReadOnlyList<IPNetwork> PrivateNetworksFor(string issuer) =>
        config.Issuers.PrivateOrigins.Contains(issuer, StringComparer.Ordinal) ? privateNetworks : [];
}
