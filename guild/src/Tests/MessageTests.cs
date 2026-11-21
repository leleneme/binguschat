// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Net;
using System.Net.Http.Json;
using Binguschat.Guild.Models.Responses;
using Xunit;

namespace Binguschat.Guild.Tests;

public sealed class MessageTests
{
    private static TestApplication App => TestProgram.App;

    [Fact]
    public async Task Retries_return_the_original_message_and_history_pages_by_cursor()
    {
        var channel = await App.ChannelAsync("history");
        var member = await App.JoinAsync();
        var clientId = Guid.NewGuid();

        using var first = await App.SendAsync(member.Token, channel, "one", clientId);
        await TestApplication.ExpectAsync(first, HttpStatusCode.Created);
        var original = (await first.Content.ReadFromJsonAsync<MessageResponse>(TestApplication.JsonOptions))!;

        // A retry after a lost response gets the same message back, not a duplicate.
        using (var retry = await App.SendAsync(member.Token, channel, "one", clientId))
        {
            await TestApplication.ExpectAsync(retry, HttpStatusCode.OK);
            Assert.Equal(original.Id, (await retry.Content.ReadFromJsonAsync<MessageResponse>(TestApplication.JsonOptions))!.Id);
        }

        using (var conflict = await App.SendAsync(member.Token, channel, "different", clientId))
        {
            await TestApplication.ExpectAsync(conflict, HttpStatusCode.Conflict, "message_conflict");
        }

        foreach (var text in new[] { "two", "three" })
        {
            using var sent = await App.SendAsync(member.Token, channel, text);
            await TestApplication.ExpectAsync(sent, HttpStatusCode.Created);
        }

        using var client = App.Client(member.Token);
        var latest = await client.GetFromJsonAsync<List<MessageResponse>>($"/api/v1/channels/{channel}/messages?limit=2", TestApplication.JsonOptions);
        Assert.Equal(["three", "two"], latest!.Select(item => item.Content));

        var older = await client.GetFromJsonAsync<List<MessageResponse>>(
            $"/api/v1/channels/{channel}/messages?before={latest[1].Cursor}", TestApplication.JsonOptions);
        Assert.Equal(["one"], older!.Select(item => item.Content));

        var newer = await client.GetFromJsonAsync<List<MessageResponse>>(
            $"/api/v1/channels/{channel}/messages?after={original.Cursor}", TestApplication.JsonOptions);
        Assert.Equal(["two", "three"], newer!.Select(item => item.Content));
    }

    [Fact]
    public async Task Authors_edit_with_revisions_and_deletes_leave_tombstones()
    {
        var modRole = await App.RoleAsync("message-mod", new { manage_messages = true });
        var channel = await App.ChannelAsync("edits");
        var author = await App.JoinAsync();
        var other = await App.JoinAsync();
        var moderator = await App.JoinAsync();
        await App.AssignAsync(moderator.Id, modRole);

        using var sent = await App.SendAsync(author.Token, channel, "draft");
        var message = (await sent.Content.ReadFromJsonAsync<MessageResponse>(TestApplication.JsonOptions))!;
        string url = $"/api/v1/channels/{channel}/messages/{message.Id}";

        using (var edited = await App.Client(author.Token).PatchAsJsonAsync(url, new { content = "final", expected_revision = 1 }))
        {
            await TestApplication.ExpectAsync(edited, HttpStatusCode.OK);
            var body = (await edited.Content.ReadFromJsonAsync<MessageResponse>(TestApplication.JsonOptions))!;
            Assert.Equal(("final", 2), (body.Content, body.Revision));
            Assert.NotNull(body.EditedAt);
        }

        using (var stale = await App.Client(author.Token).PatchAsJsonAsync(url, new { content = "lost", expected_revision = 1 }))
        {
            await TestApplication.ExpectAsync(stale, HttpStatusCode.Conflict, "revision_conflict");
        }

        using (var notMine = await App.Client(moderator.Token).PatchAsJsonAsync(url, new { content = "x", expected_revision = 2 }))
        {
            await TestApplication.ExpectAsync(notMine, HttpStatusCode.Forbidden, "not_message_author");
        }

        using (var refused = await App.Client(other.Token).DeleteAsync(url))
        {
            await TestApplication.ExpectAsync(refused, HttpStatusCode.Forbidden, "missing_permission");
        }

        using (var removed = await App.Client(moderator.Token).DeleteAsync(url))
        {
            await TestApplication.ExpectAsync(removed, HttpStatusCode.NoContent);
        }

        var history = await App.Client(other.Token).GetFromJsonAsync<List<MessageResponse>>(
            $"/api/v1/channels/{channel}/messages", TestApplication.JsonOptions);
        var tombstone = history!.Single(item => item.Id == message.Id);
        Assert.True(tombstone.Deleted);
        Assert.Null(tombstone.Content);
        Assert.Equal(3, tombstone.Revision);
    }

    [Fact]
    public async Task Slowmode_and_the_burst_limit_rate_limit_senders()
    {
        var modRole = await App.RoleAsync("slowmode-exempt", new { manage_messages = true });
        var slow = await App.ChannelAsync("slow", slowmodeSeconds: 30);
        var member = await App.JoinAsync();
        var moderator = await App.JoinAsync();
        await App.AssignAsync(moderator.Id, modRole);

        using (var first = await App.SendAsync(member.Token, slow, "first"))
        {
            await TestApplication.ExpectAsync(first, HttpStatusCode.Created);
        }

        using (var second = await App.SendAsync(member.Token, slow, "second"))
        {
            await TestApplication.ExpectAsync(second, HttpStatusCode.TooManyRequests, "slowmode");
            Assert.InRange(second.Headers.RetryAfter!.Delta!.Value.TotalSeconds, 1, 30);
        }

        for (int index = 0; index < 2; index++)
        {
            using var exempt = await App.SendAsync(moderator.Token, slow, $"mod {index}");
            await TestApplication.ExpectAsync(exempt, HttpStatusCode.Created);
        }

        // Burst limit: ten messages in five seconds, across all channels.
        var open = await App.ChannelAsync("burst");
        var sender = await App.JoinAsync();

        for (int index = 0; index < MessageLimits.Burst; index++)
        {
            using var allowed = await App.SendAsync(sender.Token, open, $"burst {index}");
            await TestApplication.ExpectAsync(allowed, HttpStatusCode.Created);
        }

        using var limited = await App.SendAsync(sender.Token, open, "too fast");
        await TestApplication.ExpectAsync(limited, HttpStatusCode.TooManyRequests, "rate_limited");

        // Retry-After is when the oldest of those leaves the window, never more than the window.
        Assert.InRange(limited.Headers.RetryAfter!.Delta!.Value.TotalSeconds, 1, MessageLimits.Window.TotalSeconds);
    }

    private static class MessageLimits
    {
        public const int Burst = Binguschat.Guild.Services.Domain.MessageService.BurstMessages;
        public static readonly TimeSpan Window = Binguschat.Guild.Services.Domain.MessageService.BurstWindow;
    }
}
