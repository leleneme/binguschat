// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Net;
using Binguschat.Guild.Services.Core;
using Xunit;

namespace Binguschat.Guild.Tests;

public sealed class NetworkRulesTests
{
    [Theory]
    [InlineData("127.0.0.1")]
    [InlineData("10.1.2.3")]
    [InlineData("172.20.0.5")]
    [InlineData("192.168.1.1")]
    [InlineData("169.254.169.254")]
    [InlineData("100.64.0.1")]
    [InlineData("0.0.0.0")]
    [InlineData("::1")]
    [InlineData("::ffff:10.0.0.1")]
    [InlineData("fd00::1")]
    [InlineData("fe80::1")]
    [InlineData("2002:a00:1::")]
    public void Internal_addresses_are_not_public(string address) =>
        Assert.False(NetworkRules.IsPublic(IPAddress.Parse(address)));

    [Theory]
    [InlineData("93.184.216.34")]
    [InlineData("1.1.1.1")]
    [InlineData("2606:4700:4700::1111")]
    public void Public_addresses_are_permitted(string address) =>
        Assert.True(NetworkRules.IsPermitted(IPAddress.Parse(address), []));

    [Fact]
    public void Private_networks_permit_only_their_own_range()
    {
        IReadOnlyList<IPNetwork> networks = [IPNetwork.Parse("10.0.0.0/8")];

        Assert.True(NetworkRules.IsPermitted(IPAddress.Parse("10.4.0.2"), networks));
        Assert.True(NetworkRules.IsPermitted(IPAddress.Parse("::ffff:10.4.0.2"), networks));
        Assert.False(NetworkRules.IsPermitted(IPAddress.Parse("192.168.0.2"), networks));
        Assert.False(NetworkRules.IsPermitted(IPAddress.Parse("127.0.0.1"), networks));
    }
}
