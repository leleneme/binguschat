// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Net;
using System.Net.Sockets;

namespace Binguschat.Guild.Services.Core;

/// <summary>Connections to servers named by users, only to addresses <see cref="NetworkRules"/> permits.</summary>
public static class CheckedConnections
{
    public static async ValueTask<Stream> ConnectAsync(
        DnsEndPoint endpoint, IReadOnlyList<IPNetwork> privateNetworks, CancellationToken cancellationToken)
    {
        var addresses = await Dns.GetHostAddressesAsync(endpoint.Host, cancellationToken);

        // Resolve once and connect to exactly the checked addresses, so DNS rebinding cannot swap them.
        if (addresses.Length == 0 || !addresses.All(address => NetworkRules.IsPermitted(address, privateNetworks)))
        {
            throw new HttpRequestException("The host resolves to an address that is not permitted");
        }

        var socket = new Socket(SocketType.Stream, ProtocolType.Tcp) { NoDelay = true };

        try
        {
            await socket.ConnectAsync(addresses, endpoint.Port, cancellationToken);
            return new NetworkStream(socket, ownsSocket: true);
        }
        catch
        {
            socket.Dispose();
            throw;
        }
    }
}
