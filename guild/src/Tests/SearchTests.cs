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

public sealed class SearchTests
{
    private static TestApplication App => TestProgram.App;

    [Fact]
    public async Task Search_combines_text_author_channel_mentions_attachments_and_dates()
    {
        // A unique word keeps this test's messages apart from everything else in the shared guild.
        string tag = "tag" + Guid.NewGuid().ToString("N")[..10];
        var general = await App.ChannelAsync("search-general");
        var random = await App.ChannelAsync("search-random");
        var alice = await App.JoinAsync();
        var bob = await App.JoinAsync();

        var hello = await SendAsync(alice.Token, general, $"{tag} hello world");
        var mention = await SendAsync(bob.Token, general, $"{tag} hey <@{alice.Id}> look");
        var upload = await UploadImageAsync(bob.Token);
        var photo = await SendAsync(bob.Token, random, $"{tag} photo", [upload]);
        var old = await SendAsync(alice.Token, random, $"{tag} ancient news");

        await App.WithDbAsync(db => db.Messages.Where(item => item.Id == old)
            .ExecuteUpdateAsync(setters => setters.SetProperty(item => item.CreatedAt, DateTimeOffset.UtcNow.AddYears(-1))));

        Assert.Equal([old, photo, mention, hello], await SearchAsync(alice.Token, $"q={tag}"));
        Assert.Equal([hello], await SearchAsync(alice.Token, $"q={tag}+world"));
        Assert.Equal([old, hello], await SearchAsync(alice.Token, $"q={tag}&author_id={alice.Id}"));
        Assert.Equal([mention, hello], await SearchAsync(alice.Token, $"q={tag}&channel_id={general}"));
        Assert.Equal([mention], await SearchAsync(alice.Token, $"q={tag}&mentions={alice.Id}"));
        Assert.Equal([photo], await SearchAsync(alice.Token, $"q={tag}&has=image"));
        Assert.Equal([photo], await SearchAsync(alice.Token, $"q={tag}&has=attachment&author_id={bob.Id}"));
        Assert.Equal([old], await SearchAsync(alice.Token, $"q={tag}&until={Uri.EscapeDataString(DateTimeOffset.UtcNow.AddDays(-1).ToString("O"))}"));
        Assert.Equal([photo, mention, hello], await SearchAsync(alice.Token,
            $"q={tag}&from={Uri.EscapeDataString(DateTimeOffset.UtcNow.AddDays(-1).ToString("O"))}"));

        // Pages continue from the last cursor.
        var first = await SearchMessagesAsync(alice.Token, $"q={tag}&limit=2");
        var next = await SearchMessagesAsync(alice.Token, $"q={tag}&limit=2&before={first[1].Cursor}");
        Assert.Equal([mention, hello], next.Select(item => item.Id));
    }

    [Fact]
    public async Task Search_never_returns_messages_the_member_cannot_read()
    {
        string tag = "tag" + Guid.NewGuid().ToString("N")[..10];
        var everyone = (await App.Client(await App.OwnerTokenAsync())
            .GetFromJsonAsync<List<RoleResponse>>("/api/v1/roles", TestApplication.JsonOptions))!.Single(role => role.IsEveryone).Id;
        var insiders = await App.RoleAsync("search-insiders");
        var secret = await App.ChannelAsync("search-secret");
        var noHistory = await App.ChannelAsync("search-no-history");
        await App.OverrideAsync(secret, everyone, new { view_channel = false });
        await App.OverrideAsync(secret, insiders, new { view_channel = true });
        await App.OverrideAsync(noHistory, everyone, new { read_history = false });
        await App.OverrideAsync(noHistory, insiders, new { read_history = true });

        var insider = await App.JoinAsync();
        var outsider = await App.JoinAsync();
        await App.AssignAsync(insider.Id, insiders);

        var hidden = await SendAsync(insider.Token, secret, $"{tag} hidden");
        var unread = await SendAsync(insider.Token, noHistory, $"{tag} unread");
        var deleted = await SendAsync(insider.Token, noHistory, $"{tag} deleted");

        using (var delete = await App.Client(insider.Token).DeleteAsync($"/api/v1/channels/{noHistory}/messages/{deleted}"))
        {
            await TestApplication.ExpectAsync(delete, HttpStatusCode.NoContent);
        }

        Assert.Equal([unread, hidden], await SearchAsync(insider.Token, $"q={tag}"));
        Assert.Empty(await SearchAsync(outsider.Token, $"q={tag}"));

        // Asking for a channel explicitly does not bypass permissions.
        Assert.Empty(await SearchAsync(outsider.Token, $"q={tag}&channel_id={secret}"));

        using var invalid = await App.Client(insider.Token).GetAsync("/api/v1/search/messages?has=video");
        await TestApplication.ExpectAsync(invalid, HttpStatusCode.UnprocessableEntity, "invalid_search");
    }

    private static async Task<Guid> SendAsync(string token, Guid channel, string content, Guid[]? attachments = null)
    {
        using var response = await App.SendAsync(token, channel, content, attachments: attachments);
        await TestApplication.ExpectAsync(response, HttpStatusCode.Created);
        return (await response.Content.ReadFromJsonAsync<MessageResponse>(TestApplication.JsonOptions))!.Id;
    }

    private static async Task<Guid> UploadImageAsync(string token)
    {
        using var response = await App.UploadAsync(token, TestApplication.Png(8, 8), "search.png");
        await TestApplication.ExpectAsync(response, HttpStatusCode.Created);
        return (await response.Content.ReadFromJsonAsync<AttachmentResponse>(TestApplication.JsonOptions))!.Id;
    }

    private static async Task<List<MessageResponse>> SearchMessagesAsync(string token, string query)
    {
        using var response = await App.Client(token).GetAsync($"/api/v1/search/messages?{query}");
        await TestApplication.ExpectAsync(response, HttpStatusCode.OK);
        return (await response.Content.ReadFromJsonAsync<List<MessageResponse>>(TestApplication.JsonOptions))!;
    }

    private static async Task<List<Guid>> SearchAsync(string token, string query) =>
        (await SearchMessagesAsync(token, query)).Select(item => item.Id).ToList();
}
