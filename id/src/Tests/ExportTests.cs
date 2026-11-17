// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Net;
using System.Net.Http.Json;
using System.Text.Json;
using Binguschat.Id.Database;
using Binguschat.Id.Database.Models;
using Binguschat.Id.Models;
using Binguschat.Id.Models.Responses;
using Binguschat.Id.Services.Core;
using Binguschat.Id.Services.Domain;
using Microsoft.EntityFrameworkCore;
using Xunit;

namespace Binguschat.Id.Tests;

public sealed class ExportTests
{
    private static TestApplication App => TestProgram.App;

    private static async Task<Guid> RequestAsync(TestAccount account)
    {
        using var client = App.Client(account.Token);
        using var response = await client.PostAsJsonAsync("/api/v1/me/data-exports", new { password = account.Password });
        await TestApplication.ExpectAsync(response, HttpStatusCode.Accepted);
        return (await response.Content.ReadFromJsonAsync<DataExportResponse>(TestApplication.JsonOptions))!.Id;
    }

    private static Task<DataExport?> ClaimAsync() => App.WithServiceAsync<DataExportService, DataExport?>(service => service.ClaimAsync(CancellationToken.None));

    private static Task GenerateAsync(DataExport job) => App.WithServiceAsync<DataExportService, bool>(async service => { await service.GenerateAsync(job, CancellationToken.None); return true; });

    [Fact]
    public async Task Export_is_owner_only_and_never_contains_credentials()
    {
        var owner = await App.AccountAsync();
        var other = await App.AccountAsync();

        var id = await RequestAsync(owner);
        Assert.Equal(id, await RequestAsync(owner));

        using var client = App.Client(owner.Token);
        using var stranger = App.Client(other.Token);

        using var denied = await stranger.GetAsync($"/api/v1/me/data-exports/{id}");
        await TestApplication.ExpectAsync(denied, HttpStatusCode.NotFound);

        using var queued = await client.GetAsync($"/api/v1/me/data-exports/{id}?download=true");
        await TestApplication.ExpectAsync(queued, HttpStatusCode.Conflict);

        var job = await ClaimAsync();
        Assert.NotNull(job);
        Assert.Equal(id, job.Id);
        await GenerateAsync(job);

        using var download = await client.GetAsync($"/api/v1/me/data-exports/{id}?download=true");
        await TestApplication.ExpectAsync(download, HttpStatusCode.OK);
        Assert.Equal("attachment", download.Content.Headers.ContentDisposition!.DispositionType);
        Assert.Contains("no-store", download.Headers.CacheControl!.ToString());

        string json = await download.Content.ReadAsStringAsync();
        using var document = JsonDocument.Parse(json);
        Assert.Equal(owner.Id.ToString(), document.RootElement.GetProperty("account").GetProperty("id").GetString());
        Assert.DoesNotContain(owner.Token, json);
        Assert.DoesNotContain(owner.Password, json);
        Assert.DoesNotContain(owner.RecoveryCode, json);
        Assert.DoesNotContain("password_hash", json);
        Assert.DoesNotContain("secret_hash", json);
    }

    [Fact]
    public async Task Restart_recovers_expired_lease_and_fences_the_old_worker()
    {
        var account = await App.AccountAsync();
        var id = await RequestAsync(account);

        var oldJob = await ClaimAsync();
        Assert.NotNull(oldJob);
        Assert.Equal(id, oldJob.Id);

        await App.RestartAsync();
        Assert.Null(await ClaimAsync());

        await App.WithDbAsync(db => db.DataExports.Where(item => item.Id == id)
            .ExecuteUpdateAsync(setters => setters.SetProperty(item => item.LeaseExpiresAt, DateTimeOffset.UtcNow.AddSeconds(-1))));

        var recovered = await ClaimAsync();
        Assert.NotNull(recovered);
        Assert.NotEqual(oldJob.LeaseId, recovered.LeaseId);

        await GenerateAsync(oldJob);

        await App.WithDbAsync(async db =>
        {
            var current = await db.DataExports.SingleAsync(item => item.Id == id);
            Assert.Equal("processing", current.Status);
            Assert.Null(current.Content);
        });

        await GenerateAsync(recovered);
        await App.RestartAsync();

        using var client = App.Client(account.Token);
        using var ready = await client.GetAsync($"/api/v1/me/data-exports/{id}?download=true");
        await TestApplication.ExpectAsync(ready, HttpStatusCode.OK);
    }

    [Fact]
    public async Task Exhausted_crashed_attempt_becomes_failed_instead_of_stuck_processing()
    {
        var account = await App.AccountAsync();
        var id = await RequestAsync(account);

        for (int attempt = 0; attempt < 3; attempt++)
        {
            var job = await ClaimAsync();
            Assert.NotNull(job);
            Assert.Equal(id, job.Id);

            await App.WithDbAsync(db => db.DataExports.Where(item => item.Id == id)
                .ExecuteUpdateAsync(setters => setters.SetProperty(item => item.LeaseExpiresAt, DateTimeOffset.UtcNow.AddSeconds(-1))));
        }

        await App.WithServiceAsync<DataExportService>(service => service.CleanupAsync(CancellationToken.None));

        await App.WithDbAsync(async db =>
        {
            var job = await db.DataExports.SingleAsync(item => item.Id == id);
            Assert.Equal("failed", job.Status);
            Assert.Null(job.Content);
            Assert.Null(job.LeaseId);
            Assert.Equal(3, job.Attempts);
        });
    }

    [Fact]
    public async Task Deleted_account_cannot_publish_a_previously_claimed_export()
    {
        var account = await App.AccountAsync();
        var id = await RequestAsync(account);
        var job = await ClaimAsync();
        Assert.NotNull(job);

        using var client = App.Client(account.Token);
        using var request = new HttpRequestMessage(HttpMethod.Delete, "/api/v1/me") { Content = JsonContent.Create(new { password = account.Password }) };
        using var deleted = await client.SendAsync(request);
        await TestApplication.ExpectAsync(deleted, HttpStatusCode.NoContent);

        await GenerateAsync(job);
        await App.WithDbAsync(async db => Assert.False(await db.DataExports.AnyAsync(item => item.Id == id)));
    }

    [Fact]
    public async Task Expired_content_is_inaccessible_before_cleanup_and_removed_after_it()
    {
        var account = await App.AccountAsync();
        var id = await RequestAsync(account);
        var job = await ClaimAsync();
        Assert.NotNull(job);
        await GenerateAsync(job);

        await App.WithDbAsync(db => db.DataExports.Where(item => item.Id == id)
            .ExecuteUpdateAsync(setters => setters.SetProperty(item => item.ExpiresAt, DateTimeOffset.UtcNow.AddSeconds(-1))));

        using var client = App.Client(account.Token);
        using var expired = await client.GetAsync($"/api/v1/me/data-exports/{id}?download=true");
        await TestApplication.ExpectAsync(expired, HttpStatusCode.Conflict);

        await App.WithServiceAsync<DataExportService>(service => service.CleanupAsync(CancellationToken.None));
        using var removed = await client.GetAsync($"/api/v1/me/data-exports/{id}");
        await TestApplication.ExpectAsync(removed, HttpStatusCode.NotFound);
    }

    [Fact]
    public async Task Transient_storage_failure_requeues_without_publishing_partial_content()
    {
        var account = await App.AccountAsync();
        using var client = App.Client(account.Token);

        using var image = new ByteArrayContent(AvatarTests.Png(4, 4));
        image.Headers.ContentType = new System.Net.Http.Headers.MediaTypeHeaderValue("image/png");
        using var uploaded = await client.PutAsync("/api/v1/me/avatar", image);
        await TestApplication.ExpectAsync(uploaded, HttpStatusCode.OK);

        var id = await RequestAsync(account);
        var job = await ClaimAsync();
        Assert.NotNull(job);

        App.Blobs.FailReads = true;
        try
        {
            await Assert.ThrowsAsync<IOException>(() => GenerateAsync(job));
        }
        finally
        {
            App.Blobs.FailReads = false;
        }

        await App.WithServiceAsync<DataExportService>(service => service.RetryAsync(job, CancellationToken.None));
        Assert.Null(await ClaimAsync());

        await App.WithDbAsync(async db =>
        {
            var queued = await db.DataExports.SingleAsync(item => item.Id == id);
            Assert.Equal("queued", queued.Status);
            Assert.Null(queued.Content);
            Assert.True(queued.NextAttemptAt > DateTimeOffset.UtcNow);

            await db.DataExports.Where(item => item.Id == id).ExecuteUpdateAsync(setters => setters
                .SetProperty(item => item.NextAttemptAt, DateTimeOffset.UtcNow.AddSeconds(-1)));
        });

        var retried = await ClaimAsync();
        Assert.NotNull(retried);
        await GenerateAsync(retried);

        using var download = await client.GetAsync($"/api/v1/me/data-exports/{id}?download=true");
        await TestApplication.ExpectAsync(download, HttpStatusCode.OK);
        using var document = JsonDocument.Parse(await download.Content.ReadAsStringAsync());
        Assert.True(document.RootElement.GetProperty("avatar_webp").GetBytesFromBase64().Length > 0);
    }
}
