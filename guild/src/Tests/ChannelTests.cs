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
    public async Task Everyone_can_chat_in_a_new_channel_without_any_configuration()
    {
        var channel = await App.ChannelAsync("general");
        var member = await App.JoinAsync();

        var listed = await ChannelsAsync(member.Token);
        var general = listed.Single(item => item.Id == channel);
        Assert.Equal(new(true, true, true, false), general.Permissions);
        Assert.Null(general.Overrides);

        using var sent = await App.SendAsync(member.Token, channel, "hello");
        await TestApplication.ExpectAsync(sent, HttpStatusCode.Created);
    }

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

    [Fact]
    public async Task Channels_reorder_densely_and_deleted_channels_disappear()
    {
        var first = await App.ChannelAsync("order-a");
        var second = await App.ChannelAsync("order-b");
        using var owner = App.Client(await App.OwnerTokenAsync());

        using (var moved = await owner.PatchAsJsonAsync($"/api/v1/channels/{second}", new { position = 0, topic = "top", slowmode_seconds = 10 }))
        {
            await TestApplication.ExpectAsync(moved, HttpStatusCode.OK);
            var body = (await moved.Content.ReadFromJsonAsync<ChannelResponse>(TestApplication.JsonOptions))!;
            Assert.Equal((0, "top", 10), (body.Position, body.Topic, body.SlowmodeSeconds));
        }

        var channels = await ChannelsAsync(await App.OwnerTokenAsync());
        Assert.Equal(Enumerable.Range(0, channels.Count), channels.Select(item => item.Position));
        Assert.Equal(second, channels[0].Id);

        using (var deleted = await owner.DeleteAsync($"/api/v1/channels/{first}"))
        {
            await TestApplication.ExpectAsync(deleted, HttpStatusCode.NoContent);
        }

        Assert.DoesNotContain(await ChannelsAsync(await App.OwnerTokenAsync()), item => item.Id == first);

        using var gone = await owner.GetAsync($"/api/v1/channels/{first}/messages");
        await TestApplication.ExpectAsync(gone, HttpStatusCode.NotFound, "channel_not_found");
    }

    private static async Task<List<ChannelResponse>> ChannelsAsync(string token) =>
        (await App.Client(token).GetFromJsonAsync<List<ChannelResponse>>("/api/v1/channels", TestApplication.JsonOptions))!;

    private static async Task<Guid> EveryoneAsync()
    {
        var roles = await App.Client(await App.OwnerTokenAsync()).GetFromJsonAsync<List<RoleResponse>>("/api/v1/roles", TestApplication.JsonOptions);
        return roles!.Single(role => role.IsEveryone).Id;
    }
}
