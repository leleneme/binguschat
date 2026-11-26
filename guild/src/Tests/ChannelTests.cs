// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Net;
using System.Net.Http.Json;
using Binguschat.Guild.Models.Responses;
using Microsoft.EntityFrameworkCore;
using Xunit;

namespace Binguschat.Guild.Tests;

public sealed class ChannelTests
{
    private static TestApplication App => TestProgram.App;

    [Fact]
    public async Task Overrides_make_private_and_read_only_channels()
    {
        var mods = await App.RoleAsync("mods-overrides");
        var everyone = await EveryoneAsync();
        var moderator = await App.JoinAsync();
        var member = await App.JoinAsync();
        await App.AssignAsync(moderator.Id, mods);

        // Private: hidden from everyone, visible to mods. A false on everyone does not cancel mods' true.
        var secret = await App.ChannelAsync("mods-only");
        await App.OverrideAsync(secret, everyone, new { view_channel = false });
        await App.OverrideAsync(secret, mods, new { view_channel = true });

        Assert.DoesNotContain(await ChannelsAsync(member.Token), item => item.Id == secret);
        Assert.Contains(await ChannelsAsync(moderator.Token), item => item.Id == secret);

        using (var hidden = await App.Client(member.Token).GetAsync($"/api/v1/channels/{secret}/messages"))
        {
            await TestApplication.ExpectAsync(hidden, HttpStatusCode.NotFound, "channel_not_found");
        }

        using (var allowed = await App.SendAsync(moderator.Token, secret, "mods only"))
        {
            await TestApplication.ExpectAsync(allowed, HttpStatusCode.Created);
        }

        // Read-only: everyone can read but not send; mods still can.
        var announcements = await App.ChannelAsync("announcements");
        await App.OverrideAsync(announcements, everyone, new { send_messages = false });
        await App.OverrideAsync(announcements, mods, new { send_messages = true });

        using (var refused = await App.SendAsync(member.Token, announcements, "hi"))
        {
            await TestApplication.ExpectAsync(refused, HttpStatusCode.Forbidden, "missing_permission");
        }

        using (var posted = await App.SendAsync(moderator.Token, announcements, "news"))
        {
            await TestApplication.ExpectAsync(posted, HttpStatusCode.Created);
        }

        using var read = await App.Client(member.Token).GetAsync($"/api/v1/channels/{announcements}/messages");
        await TestApplication.ExpectAsync(read, HttpStatusCode.OK);
    }

    [Fact]
    public async Task Channel_managers_follow_rank_and_cannot_grant_what_they_lack()
    {
        var managerRole = await App.RoleAsync("channel-manager", new { manage_channels = true });
        var lower = await App.RoleAsync("below-manager");
        var manager = await App.JoinAsync();
        await App.AssignAsync(manager.Id, managerRole);
        var channel = await App.ChannelAsync("managed");
        using var client = App.Client(manager.Token);

        using (var own = await client.PutAsJsonAsync($"/api/v1/channels/{channel}/overrides/{managerRole}", new { send_messages = false }))
        {
            await TestApplication.ExpectAsync(own, HttpStatusCode.Forbidden, "insufficient_rank");
        }

        using (var grant = await client.PutAsJsonAsync($"/api/v1/channels/{channel}/overrides/{lower}", new { manage_messages = true }))
        {
            await TestApplication.ExpectAsync(grant, HttpStatusCode.Forbidden, "cannot_grant_permission");
        }

        using (var set = await client.PutAsJsonAsync($"/api/v1/channels/{channel}/overrides/{lower}", new { send_messages = false }))
        {
            await TestApplication.ExpectAsync(set, HttpStatusCode.OK);
        }

        // Setting every value back to inherit removes the row entirely.
        using (var cleared = await client.PutAsJsonAsync($"/api/v1/channels/{channel}/overrides/{lower}", new { }))
        {
            await TestApplication.ExpectAsync(cleared, HttpStatusCode.OK);
        }

        Assert.False(await App.WithDbAsync(db => db.ChannelRoleOverrides.AnyAsync(item => item.ChannelId == channel)));

        // Without manage_channels: refused.
        var member = await App.JoinAsync();
        using var plain = await App.Client(member.Token).PatchAsJsonAsync($"/api/v1/channels/{channel}", new { name = "mine" });
        await TestApplication.ExpectAsync(plain, HttpStatusCode.Forbidden, "missing_permission");
    }

    private static async Task<List<ChannelResponse>> ChannelsAsync(string token) =>
        (await App.Client(token).GetFromJsonAsync<List<ChannelResponse>>("/api/v1/channels", TestApplication.JsonOptions))!;

    private static async Task<Guid> EveryoneAsync()
    {
        var roles = await App.Client(await App.OwnerTokenAsync()).GetFromJsonAsync<List<RoleResponse>>("/api/v1/roles", TestApplication.JsonOptions);
        return roles!.Single(role => role.IsEveryone).Id;
    }
}
