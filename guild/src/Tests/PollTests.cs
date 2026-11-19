// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Diagnostics;
using System.Net;
using System.Net.Http.Json;
using System.Text.Json;
using Binguschat.Guild.Database.Models;
using Binguschat.Guild.Models.Responses;
using Binguschat.Guild.Services.Events;
using Microsoft.EntityFrameworkCore;
using Xunit;

namespace Binguschat.Guild.Tests;

public sealed class PollTests
{
    private static TestApplication App => TestProgram.App;

    [Fact]
    public async Task Polls_return_mentions_in_full_and_only_counts_for_the_rest()
    {
        var everyone = (await App.Client(await App.OwnerTokenAsync())
            .GetFromJsonAsync<List<RoleResponse>>("/api/v1/roles", TestApplication.JsonOptions))!.Single(role => role.IsEveryone).Id;
        var open = await App.ChannelAsync("poll-open");
        var hidden = await App.ChannelAsync("poll-hidden");
        await App.OverrideAsync(hidden, everyone, new { view_channel = false });

        var reader = await App.JoinAsync();
        var writer = await App.JoinAsync();

        // Without a cursor, a poll answers at once with the head: where background polling starts.
        var start = await PollAsync(reader.Token);
        Assert.False(start.More);
        Assert.Empty(start.Relevant);
        Assert.Equal(0, start.Activity.Events);
        Assert.Equal(24 * 3600, start.RetentionSeconds);

        var mention = await SendAsync(writer.Token, open, $"hey <@{reader.Id}>");
        await SendAsync(writer.Token, open, "just chatting");
        var edited = await SendAsync(writer.Token, open, $"also <@{reader.Id}>");
        var deleted = await SendAsync(writer.Token, open, $"oops <@{reader.Id}>");

        // The owner writes in the hidden channel: neither the mention nor the message may reach the reader.
        var owner = await App.OwnerTokenAsync();
        await SendAsync(owner, hidden, $"secret <@{reader.Id}>");

        using (var edit = await App.Client(writer.Token).PatchAsJsonAsync($"/api/v1/channels/{open}/messages/{edited}",
            new { content = "no mention anymore", expected_revision = 1 }))
        {
            await TestApplication.ExpectAsync(edit, HttpStatusCode.OK);
        }

        using (var delete = await App.Client(writer.Token).DeleteAsync($"/api/v1/channels/{open}/messages/{deleted}"))
        {
            await TestApplication.ExpectAsync(delete, HttpStatusCode.NoContent);
        }

        var answer = await PollAsync(reader.Token, start.Cursor);

        // Only the mention that still stands is returned, as the same frame the socket sends.
        var relevant = Assert.Single(answer.Relevant);
        Assert.Equal("message.created", relevant.Type);
        Assert.Equal(mention, relevant.ResourceId);
        Assert.Equal($"hey <@{reader.Id}>", ((JsonElement)relevant.Data!).GetProperty("content").GetString());

        // Four messages, one edit and one delete are visible; the hidden channel is not counted at all.
        var channel = Assert.Single(answer.Activity.Channels);
        Assert.Equal(open, channel.ChannelId);
        Assert.Equal(4, channel.Messages);
        Assert.Equal(6, answer.Activity.Events);
        Assert.False(answer.More);

        // Polling again after the answer's cursor finds nothing new.
        var again = await PollAsync(reader.Token, answer.Cursor);
        Assert.Equal(answer.Cursor, again.Cursor);
        Assert.Equal(0, again.Activity.Events);
    }

    [Fact]
    public async Task Changes_to_your_own_membership_are_relevant()
    {
        var role = await App.RoleAsync("poll-assigned");
        var member = await App.JoinAsync();
        var other = await App.JoinAsync();
        var start = await PollAsync(member.Token);

        await App.AssignAsync(other.Id, role);
        await App.AssignAsync(member.Id, role);

        var answer = await PollAsync(member.Token, start.Cursor);
        var relevant = Assert.Single(answer.Relevant);
        Assert.Equal("member.updated", relevant.Type);
        Assert.Equal(member.Id, relevant.ResourceId);
        Assert.Equal(2, answer.Activity.Events);
    }

    [Fact]
    public async Task Held_polls_wake_on_visible_events_and_yield_to_newer_polls()
    {
        var channel = await App.ChannelAsync("poll-held");
        var reader = await App.JoinAsync();
        var writer = await App.JoinAsync();
        var start = await PollAsync(reader.Token);

        // Held until a visible event is delivered, well before the wait ends.
        var clock = Stopwatch.StartNew();
        var held = PollAsync(reader.Token, start.Cursor, wait: 20);
        await Task.Delay(300);
        Assert.False(held.IsCompleted);

        await SendAsync(writer.Token, channel, "wake up");
        var woken = await held.WaitAsync(TimeSpan.FromSeconds(10));
        Assert.True(clock.Elapsed < TimeSpan.FromSeconds(10));
        Assert.Equal(1, woken.Activity.Events);

        // A second poll of the same session releases the first, which answers with nothing new.
        var first = PollAsync(reader.Token, woken.Cursor, wait: 20);
        await Task.Delay(300);
        var second = PollAsync(reader.Token, woken.Cursor, wait: 1);

        var released = await first.WaitAsync(TimeSpan.FromSeconds(10));
        Assert.Equal(woken.Cursor, released.Cursor);
        Assert.Equal(0, released.Activity.Events);

        // The wait ends with nothing new and the same cursor.
        var timedOut = await second.WaitAsync(TimeSpan.FromSeconds(10));
        Assert.Equal(woken.Cursor, timedOut.Cursor);
    }

    [Fact]
    public async Task Answers_are_bounded_and_old_or_unknown_cursors_are_refused()
    {
        var member = await App.JoinAsync();
        var start = await PollAsync(member.Token);
        long head = long.Parse(start.Cursor);

        // More relevant events than an answer returns: it ends at the last one returned, and says so.
        await App.WithDbAsync(async db =>
        {
            for (int index = 1; index <= EventPolls.MaxRelevant + 1; index++)
            {
                db.GuildEvents.Add(new GuildEvent { Sequence = head + index, Type = "member.updated", MemberId = member.Id, ResourceId = member.Id });
            }

            await db.SaveChangesAsync();
            await db.EventHeads.ExecuteUpdateAsync(setters => setters.SetProperty(item => item.LastSequence, head + EventPolls.MaxRelevant + 1));
        });

        var first = await PollAsync(member.Token, start.Cursor);
        Assert.True(first.More);
        Assert.Equal(EventPolls.MaxRelevant, first.Relevant.Count);
        Assert.Equal((head + EventPolls.MaxRelevant).ToString(), first.Cursor);

        var rest = await PollAsync(member.Token, first.Cursor);
        Assert.False(rest.More);
        Assert.Single(rest.Relevant);

        await App.Application.Services.GetRequiredService<EventDispatcher>().DispatchPendingAsync(CancellationToken.None);

        using var client = App.Client(member.Token);

        // A cursor this guild never issued is a client bug.
        using (var unknown = await client.GetAsync($"/api/v1/events/poll?after={long.MaxValue}"))
        {
            await TestApplication.ExpectAsync(unknown, HttpStatusCode.BadRequest, "invalid_cursor");
        }

        // Events past retention are gone: the client must load a snapshot instead.
        await App.Application.Services.GetRequiredService<EventRetentionWorker>().PruneAsync(DateTimeOffset.UtcNow.AddMinutes(1), CancellationToken.None);

        using (var old = await client.GetAsync($"/api/v1/events/poll?after={start.Cursor}"))
        {
            await TestApplication.ExpectAsync(old, HttpStatusCode.Conflict, "resync_required");
        }
    }

    [Fact]
    public async Task Polling_requires_a_session()
    {
        using var anonymous = await App.Client().GetAsync("/api/v1/events/poll");
        await TestApplication.ExpectAsync(anonymous, HttpStatusCode.Unauthorized);
    }

    private static async Task<PollResponse> PollAsync(string token, string? after = null, int wait = 0)
    {
        using var client = App.Client(token);
        var query = after is null ? $"?wait={wait}" : $"?after={after}&wait={wait}";

        using var response = await client.GetAsync($"/api/v1/events/poll{query}");
        await TestApplication.ExpectAsync(response, HttpStatusCode.OK);

        return (await response.Content.ReadFromJsonAsync<PollResponse>(TestApplication.JsonOptions))!;
    }

    private static async Task<Guid> SendAsync(string token, Guid channel, string content)
    {
        using var response = await App.SendAsync(token, channel, content);
        await TestApplication.ExpectAsync(response, HttpStatusCode.Created);
        return (await response.Content.ReadFromJsonAsync<MessageResponse>(TestApplication.JsonOptions))!.Id;
    }
}
