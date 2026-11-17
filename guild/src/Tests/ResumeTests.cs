// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Net;
using System.Net.Http.Json;
using System.Text.Json;
using Binguschat.Guild.Database.Models;
using Binguschat.Guild.Models.Responses;
using Binguschat.Guild.Services.Events;
using Microsoft.AspNetCore.TestHost;
using Microsoft.EntityFrameworkCore;
using Xunit;

namespace Binguschat.Guild.Tests;

public sealed class ResumeTests
{
    private static TestApplication App => TestProgram.App;

    [Fact]
    public async Task A_snapshot_and_its_cursor_start_a_gapless_stream()
    {
        var channel = await App.ChannelAsync("snapshot-channel");
        var reader = await App.JoinAsync();
        var writer = await App.JoinAsync();

        var snapshot = (await App.Client(reader.Token).GetFromJsonAsync<SnapshotResponse>("/api/v1/snapshot", TestApplication.JsonOptions))!;
        Assert.Contains(snapshot.Channels, item => item.Id == channel && item.Permissions.SendMessages);
        Assert.Contains(snapshot.Roles, role => role.IsEveryone);
        Assert.Equal(reader.Id, snapshot.Self.Member.Id);

        // Written after the snapshot: it must arrive on the stream that starts from the snapshot's cursor.
        var sent = await SendAsync(writer.Token, channel, "after the snapshot");

        await using var events = await EventClient.ConnectAsync(App, reader.Token, snapshot.Cursor);
        Assert.True(events.Ready.GetProperty("resumed").GetBoolean());
        Assert.Equal(snapshot.Cursor, events.Ready.GetProperty("cursor").GetString());

        await events.WaitForAsync("message.created", frame => frame.GetProperty("resource_id").GetGuid() == sent);
    }

    [Fact]
    public async Task Resuming_replays_missed_events_with_current_data_and_permissions()
    {
        var everyone = (await App.Client(await App.OwnerTokenAsync())
            .GetFromJsonAsync<List<RoleResponse>>("/api/v1/roles", TestApplication.JsonOptions))!.Single(role => role.IsEveryone).Id;
        var insiders = await App.RoleAsync("resume-insiders");
        var open = await App.ChannelAsync("resume-open");
        var hidden = await App.ChannelAsync("resume-hidden");
        await App.OverrideAsync(hidden, everyone, new { view_channel = false });
        await App.OverrideAsync(hidden, insiders, new { view_channel = true });

        var member = await App.JoinAsync();
        var insider = await App.JoinAsync();
        await App.AssignAsync(insider.Id, insiders);

        string cursor;

        await using (var first = await EventClient.ConnectAsync(App, member.Token))
        {
            cursor = first.Ready.GetProperty("cursor").GetString()!;
        }

        // While disconnected: a message, a message later deleted, and a message in a hidden channel.
        var kept = await SendAsync(insider.Token, open, "kept");
        var regretted = await SendAsync(insider.Token, open, "regretted");
        var secret = await SendAsync(insider.Token, hidden, "secret");

        using (var delete = await App.Client(insider.Token).DeleteAsync($"/api/v1/channels/{open}/messages/{regretted}"))
        {
            await TestApplication.ExpectAsync(delete, HttpStatusCode.NoContent);
        }

        await App.Application.Services.GetRequiredService<EventDispatcher>().DispatchPendingAsync(CancellationToken.None);

        await using var resumed = await EventClient.ConnectAsync(App, member.Token, cursor);
        Assert.True(resumed.Ready.GetProperty("resumed").GetBoolean());

        var frames = await resumed.DrainAsync();
        var messages = frames.Where(frame => frame.GetProperty("type").GetString()!.StartsWith("message.")).ToList();

        // Cursors arrive in order, and replay uses current state: the deleted message has no content.
        var cursors = frames.Select(frame => long.Parse(frame.GetProperty("cursor").GetString()!)).ToList();
        Assert.Equal(cursors.Order(), cursors);
        Assert.Equal("kept", Data(messages, "message.created", kept).GetProperty("content").GetString());
        Assert.True(Data(messages, "message.created", regretted).GetProperty("deleted").GetBoolean());
        Assert.Equal(JsonValueKind.Null, Data(messages, "message.created", regretted).GetProperty("content").ValueKind);
        Assert.Contains(messages, frame => frame.GetProperty("type").GetString() == "message.deleted");
        Assert.DoesNotContain(messages, frame => frame.GetProperty("resource_id").GetGuid() == secret);
    }

    [Fact]
    public async Task Cursors_that_are_too_old_or_unknown_are_refused_before_upgrading()
    {
        var member = await App.JoinAsync();
        string cursor;

        await using (var first = await EventClient.ConnectAsync(App, member.Token))
        {
            cursor = first.Ready.GetProperty("cursor").GetString()!;
        }

        // More missed events than a resume carries: refetch a snapshot instead.
        await App.WithDbAsync(async db =>
        {
            long head = await db.EventHeads.Select(item => item.LastSequence).SingleAsync();

            for (int index = 1; index <= EventDispatcher.MaxReplay + 1; index++)
            {
                db.GuildEvents.Add(new GuildEvent { Sequence = head + index, Type = "test.filler" });
            }

            await db.SaveChangesAsync();
            await db.EventHeads.ExecuteUpdateAsync(setters => setters.SetProperty(item => item.LastSequence, head + EventDispatcher.MaxReplay + 1));
        });

        await App.Application.Services.GetRequiredService<EventDispatcher>().DispatchPendingAsync(CancellationToken.None);
        Assert.Contains("409", await RefusedAsync(member.Token, cursor));

        // Events past retention are gone: resuming from before them is refused too.
        await App.Application.Services.GetRequiredService<EventRetentionWorker>().PruneAsync(DateTimeOffset.UtcNow.AddMinutes(1), CancellationToken.None);
        Assert.Contains("409", await RefusedAsync(member.Token, cursor));

        // A cursor this guild never issued is a client bug, not a resync.
        Assert.Contains("400", await RefusedAsync(member.Token, long.MaxValue.ToString()));

        using var plain = App.Client(member.Token);
        var snapshot = (await plain.GetFromJsonAsync<SnapshotResponse>("/api/v1/snapshot", TestApplication.JsonOptions))!;
        await using var fresh = await EventClient.ConnectAsync(App, member.Token, snapshot.Cursor);
        Assert.True(fresh.Ready.GetProperty("resumed").GetBoolean());
    }

    private static JsonElement Data(List<JsonElement> frames, string type, Guid resource) =>
        frames.First(frame => frame.GetProperty("type").GetString() == type && frame.GetProperty("resource_id").GetGuid() == resource)
            .GetProperty("data");

    private static async Task<string> RefusedAsync(string token, string after)
    {
        var client = App.Application.GetTestServer().CreateWebSocketClient();
        client.ConfigureRequest = request => request.Headers.Authorization = $"Bearer {token}";

        var error = await Assert.ThrowsAnyAsync<Exception>(() =>
            client.ConnectAsync(new Uri($"wss://guild.test/api/v1/events?after={after}"), CancellationToken.None));

        return error.Message;
    }

    private static async Task<Guid> SendAsync(string token, Guid channel, string content)
    {
        using var response = await App.SendAsync(token, channel, content);
        await TestApplication.ExpectAsync(response, HttpStatusCode.Created);
        return (await response.Content.ReadFromJsonAsync<MessageResponse>(TestApplication.JsonOptions))!.Id;
    }
}
