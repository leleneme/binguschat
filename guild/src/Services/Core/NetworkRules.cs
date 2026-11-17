// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Net;

namespace Binguschat.Guild.Services.Core;

/// <summary>Classifies addresses an outgoing discovery request may connect to.</summary>
public static class NetworkRules
{
    // Loopback, private, link-local (including cloud metadata), shared, reserved, documentation,
    // multicast, and IPv6 transition ranges that can embed or reach any of those.
    private static readonly IPNetwork[] NonPublic =
    [
        .. new[]
        {
            "0.0.0.0/8", "10.0.0.0/8", "100.64.0.0/10", "127.0.0.0/8", "169.254.0.0/16", "172.16.0.0/12",
            "192.0.0.0/24", "192.0.2.0/24", "192.88.99.0/24", "192.168.0.0/16", "198.18.0.0/15",
            "198.51.100.0/24", "203.0.113.0/24", "224.0.0.0/4", "240.0.0.0/4",
            "::/128", "::1/128", "64:ff9b::/96", "64:ff9b:1::/48", "100::/64", "2001::/32", "2001:db8::/32",
            "2002::/16", "fc00::/7", "fe80::/10", "ff00::/8"
        }.Select(IPNetwork.Parse)
    ];

    public static IPAddress Normalize(IPAddress address) => address.IsIPv4MappedToIPv6 ? address.MapToIPv4() : address;

    public static bool IsPublic(IPAddress address)
    {
        var normalized = Normalize(address);
        return !NonPublic.Any(network => network.BaseAddress.AddressFamily == normalized.AddressFamily && network.Contains(normalized));
    }

    public static bool IsPermitted(IPAddress address, IReadOnlyList<IPNetwork> privateNetworks)
    {
        var normalized = Normalize(address);

        return IsPublic(normalized) || privateNetworks.Any(network =>
            network.BaseAddress.AddressFamily == normalized.AddressFamily && network.Contains(normalized));
    }
}
