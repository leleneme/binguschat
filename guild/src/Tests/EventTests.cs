// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Net;
using System.Net.Http.Json;
using System.Net.WebSockets;
using Binguschat.Guild.Models.Responses;
using Binguschat.Guild.Services.Events;
using Microsoft.AspNetCore.TestHost;
using Microsoft.EntityFrameworkCore;
using Xunit;

namespace Binguschat.Guild.Tests;

public sealed class EventTests
{
    private static TestApplication App => TestProgram.App;

    [Fact]
    public async Task The_socket_requires_a_session_and_a_websocket_upgrade()
    {
        var member = await App.JoinAsync();

        using (var plain = await App.Client(member.Token).GetAsync("/api/v1/events"))
        {
            await TestApplication.ExpectAsync(plain, HttpStatusCode.BadRequest, "websocket_required");
        }

        var client = App.Application.GetTestServer().CreateWebSocketClient();
        var refused = await Assert.ThrowsAnyAsync<Exception>(() => client.ConnectAsync(new Uri("wss://guild.test/api/v1/events"), CancellationToken.None));
        Assert.Contains("401", refused.Message);
    }

    [Fact]
    public async Task Message_events_reach_only_members_who_can_see_the_channel()
    {
        var everyone = (await App.Client(await App.OwnerTokenAsync())
            .GetFromJsonAsync<List<RoleResponse>>("/api/v1/roles", TestApplication.JsonOptions))!.Single(role => role.IsEveryone).Id;
        var insiders = await App.RoleAsync("event-insiders");
        var hidden = await App.ChannelAsync("event-hidden");
        var visible = await App.ChannelAsync("event-visible");
        await App.OverrideAsync(hidden, everyone, new { view_channel = false });
        await App.OverrideAsync(hidden, insiders, new { view_channel = true });

        var insider = await App.JoinAsync();
        var outsider = await App.JoinAsync();
        await App.AssignAsync(insider.Id, insiders);

        await using var insiderEvents = await EventClient.ConnectAsync(App, insider.Token);
        await using var outsiderEvents = await EventClient.ConnectAsync(App, outsider.Token);
        Assert.Matches("^[0-9]+$", insiderEvents.Ready.GetProperty("cursor").GetString());

        using (var secret = await App.SendAsync(insider.Token, hidden, "secret"))
        {
            await TestApplication.ExpectAsync(secret, HttpStatusCode.Created);
        }

        using (var shared = await App.SendAsync(insider.Token, visible, "shared"))
        {
            await TestApplication.ExpectAsync(shared, HttpStatusCode.Created);
        }

        var seen = await insiderEvents.WaitForAsync("message.created",
            frame => frame.GetProperty("channel_id").GetGuid() == hidden);
        Assert.Equal("secret", seen.GetProperty("data").GetProperty("content").GetString());

        // The outsider gets the shared message, and never the hidden one.
        var outsiderFrames = await outsiderEvents.DrainAsync();
        var created = outsiderFrames.Where(frame => frame.GetProperty("type").GetString() == "message.created").ToList();
        Assert.Contains(created, frame => frame.GetProperty("channel_id").GetGuid() == visible);
        Assert.DoesNotContain(created, frame => frame.GetProperty("channel_id").GetGuid() == hidden);
    }

    [Fact]
    public async Task Deleted_messages_arrive_as_tombstones_without_content()
    {
        var channel = await App.ChannelAsync("event-deletes");
        var member = await App.JoinAsync();
        await using var events = await EventClient.ConnectAsync(App, member.Token);

        using var sent = await App.SendAsync(member.Token, channel, "regret");
        var message = (await sent.Content.ReadFromJsonAsync<MessageResponse>(TestApplication.JsonOptions))!;

        using (var deleted = await App.Client(member.Token).DeleteAsync($"/api/v1/channels/{channel}/messages/{message.Id}"))
        {
            await TestApplication.ExpectAsync(deleted, HttpStatusCode.NoContent);
        }

        var tombstone = await events.WaitForAsync("message.deleted", frame => frame.GetProperty("resource_id").GetGuid() == message.Id);
        Assert.True(tombstone.GetProperty("data").GetProperty("deleted").GetBoolean());
        Assert.Equal(System.Text.Json.JsonValueKind.Null, tombstone.GetProperty("data").GetProperty("content").ValueKind);
        Assert.Equal(2, tombstone.GetProperty("revision").GetInt32());
    }

    [Fact]
    public async Task Sockets_close_when_their_session_or_membership_ends()
    {
        var kickRole = await App.RoleAsync("event-kicker", new { kick_members = true });
        var moderator = await App.JoinAsync();
        await App.AssignAsync(moderator.Id, kickRole);

        // Kicked: the member's socket closes with the "removed" code.
        var kicked = await App.JoinAsync();
        var kickedEvents = await EventClient.ConnectAsync(App, kicked.Token);

        using (var kick = await App.Client(moderator.Token).DeleteAsync($"/api/v1/members/{kicked.Id}"))
        {
            await TestApplication.ExpectAsync(kick, HttpStatusCode.NoContent);
        }

        Assert.Equal(EventCloseCodes.Removed, await kickedEvents.ClosedAsync());

        // Logging out (revoking the session) closes its socket immediately.
        var member = await App.JoinAsync();
        var self = (await App.Client(member.Token).GetFromJsonAsync<List<SessionSummaryResponse>>("/api/v1/auth/sessions",
            TestApplication.JsonOptions))!.Single();
        var loggedOut = await EventClient.ConnectAsync(App, member.Token);

        using (var logout = await App.Client(member.Token).DeleteAsync($"/api/v1/auth/sessions/{self.SessionId}"))
        {
            await TestApplication.ExpectAsync(logout, HttpStatusCode.NoContent);
        }

        Assert.Equal(EventCloseCodes.InvalidSession, await loggedOut.ClosedAsync());

        // A second socket for the same session replaces the first.
        var other = await App.JoinAsync();
        var first = await EventClient.ConnectAsync(App, other.Token);
        await using var second = await EventClient.ConnectAsync(App, other.Token);
        Assert.Equal(EventCloseCodes.Replaced, await first.ClosedAsync());

        // Past the identity hard deadline, the periodic sweep closes the socket.
        var session = (await App.Client(other.Token).GetFromJsonAsync<List<SessionSummaryResponse>>("/api/v1/auth/sessions",
            TestApplication.JsonOptions))!.Single();
        await App.WithDbAsync(db => db.GuildSessions.Where(item => item.Id == session.SessionId)
            .ExecuteUpdateAsync(setters => setters.SetProperty(item => item.IdentityVerifiedAt, DateTimeOffset.UtcNow.AddDays(-38))));

        await App.Application.Services.GetRequiredService<EventDispatcher>().SweepAsync(CancellationToken.None);
        Assert.Equal(EventCloseCodes.RevalidationRequired, await second.ClosedAsync());

        await kickedEvents.DisposeAsync();
        await loggedOut.DisposeAsync();
        await first.DisposeAsync();
    }

    [Fact]
    public async Task Membership_and_role_changes_are_announced()
    {
        var watcher = await App.JoinAsync();
        await using var events = await EventClient.ConnectAsync(App, watcher.Token);

        var role = await App.RoleAsync("announced");
        var created = await events.WaitForAsync("role.created", frame => frame.GetProperty("resource_id").GetGuid() == role);
        Assert.Equal("announced", created.GetProperty("data").GetProperty("name").GetString());

        var joined = await App.JoinAsync();
        var announcement = await events.WaitForAsync("member.joined", frame => frame.GetProperty("resource_id").GetGuid() == joined.Id);
        Assert.Equal("romulo", announcement.GetProperty("data").GetProperty("username").GetString());

        using (var leave = await App.Client(joined.Token).DeleteAsync("/api/v1/members/me"))
        {
            await TestApplication.ExpectAsync(leave, HttpStatusCode.NoContent);
        }

        await events.WaitForAsync("member.removed", frame => frame.GetProperty("resource_id").GetGuid() == joined.Id);
    }
}
