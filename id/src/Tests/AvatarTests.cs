// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Net;
using System.Net.Http.Headers;
using System.Net.Http.Json;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;
using Binguschat.Id.Database;
using Binguschat.Id.Models;
using Binguschat.Id.Models.Responses;
using Binguschat.Id.Services.Core;
using Binguschat.Id.Services.Domain;
using Microsoft.EntityFrameworkCore;
using Xunit;

namespace Binguschat.Id.Tests;

public sealed class AvatarTests
{
    private static TestApplication App => TestProgram.App;

    internal static byte[] Png(int width = 2, int height = 2)
    {
        byte[] pixels = new byte[width * height * 3];
        for (int pixel = 0; pixel < pixels.Length; pixel++)
            pixels[pixel] = (byte)((pixel / 3) % 2 == 0 ? 0 : 255);

        using var image = NetVips.Image.NewFromMemory(pixels, width, height, 3, NetVips.Enums.BandFormat.Uchar);
        return image.PngsaveBuffer();
    }

    private static async Task<HttpResponseMessage> Upload(HttpClient client, byte[] bytes, string type = "image/png")
    {
        using var content = new ByteArrayContent(bytes);
        content.Headers.ContentType = new MediaTypeHeaderValue(type);
        return await client.PutAsync("/api/v1/me/avatar", content);
    }

    [Fact]
    public async Task Upload_normalizes_pixels_and_public_delivery_supports_ETags_with_generic_storage()
    {
        var account = await App.AccountAsync();
        using var client = App.Client(account.Token);

        using var uploaded = await Upload(client, Png());
        await TestApplication.ExpectAsync(uploaded, HttpStatusCode.OK);
        var avatar = (await uploaded.Content.ReadFromJsonAsync<AvatarResponse>(TestApplication.JsonOptions))!;

        using var anonymous = App.Client();
        using var delivery = await anonymous.GetAsync(new Uri(avatar.Avatar).AbsolutePath);
        await TestApplication.ExpectAsync(delivery, HttpStatusCode.OK);

        Assert.Equal("image/webp", delivery.Content.Headers.ContentType!.MediaType);
        Assert.Contains("immutable", delivery.Headers.CacheControl!.ToString());
        Assert.Equal("nosniff", Assert.Single(delivery.Headers.GetValues("X-Content-Type-Options")));

        using var normalized = NetVips.Image.WebploadBuffer(await delivery.Content.ReadAsByteArrayAsync());
        Assert.Equal(500, normalized.Width);
        Assert.Equal(500, normalized.Height);
        Assert.Equal(0, normalized.Getpoint(0, 0)[0]);
        Assert.Equal(255, normalized.Getpoint(499, 0)[0]);
        Assert.Equal(0, normalized.Getpoint(249, 0)[0]);
        Assert.Equal(255, normalized.Getpoint(250, 0)[0]);

        using var conditional = new HttpRequestMessage(HttpMethod.Get, new Uri(avatar.Avatar).AbsolutePath);
        conditional.Headers.IfNoneMatch.Add(delivery.Headers.ETag!);
        using var cached = await anonymous.SendAsync(conditional);
        await TestApplication.ExpectAsync(cached, HttpStatusCode.NotModified);

        using var duplicate = await Upload(client, Png());
        await TestApplication.ExpectAsync(duplicate, HttpStatusCode.OK);
        Assert.Equal(avatar, await duplicate.Content.ReadFromJsonAsync<AvatarResponse>(TestApplication.JsonOptions));
    }

    [Fact]
    public async Task Bad_uploads_do_not_change_the_profile()
    {
        var account = await App.AccountAsync();
        using var client = App.Client(account.Token);

        using var rectangle = await Upload(client, Png(3, 2));
        await TestApplication.ExpectAsync(rectangle, HttpStatusCode.UnprocessableEntity);

        using var mimeMismatch = await Upload(client, Png(), "image/jpeg");
        await TestApplication.ExpectAsync(mimeMismatch, HttpStatusCode.UnsupportedMediaType);

        using var corrupt = await Upload(client, "not an image"u8.ToArray());
        await TestApplication.ExpectAsync(corrupt, HttpStatusCode.BadRequest);

        using var oversized = await Upload(client, new byte[5 * 1024 * 1024 + 1]);
        await TestApplication.ExpectAsync(oversized, HttpStatusCode.RequestEntityTooLarge);

        await App.WithDbAsync(async db =>
        {
            var user = await db.Users.SingleAsync(item => item.Id == account.Id);
            Assert.Null(user.AvatarBlob);
            Assert.Equal(1, user.ProfileVersion);
        });
    }

    [Fact]
    public async Task Shared_avatar_cleanup_waits_until_the_last_reference_is_removed()
    {
        var first = await App.AccountAsync();
        var second = await App.AccountAsync();
        using var one = App.Client(first.Token);
        using var two = App.Client(second.Token);

        using var a = await Upload(one, Png(3, 3));
        using var b = await Upload(two, Png(3, 3));
        await TestApplication.ExpectAsync(a, HttpStatusCode.OK);
        await TestApplication.ExpectAsync(b, HttpStatusCode.OK);

        var avatar = (await a.Content.ReadFromJsonAsync<AvatarResponse>(TestApplication.JsonOptions))!;
        var other = (await b.Content.ReadFromJsonAsync<AvatarResponse>(TestApplication.JsonOptions))!;
        Assert.Equal(avatar.Avatar, other.Avatar);

        string reference = "";
        await App.WithDbAsync(async db => reference = (await db.Users.SingleAsync(item => item.Id == first.Id)).AvatarBlob!);

        using var removed = await one.DeleteAsync("/api/v1/me/avatar");
        await TestApplication.ExpectAsync(removed, HttpStatusCode.OK);

        await App.WithDbAsync(db => db.BlobCleanup.Where(item => item.Reference == reference)
            .ExecuteUpdateAsync(setters => setters.SetProperty(item => item.DueAt, DateTimeOffset.UtcNow.AddSeconds(-1))));
        await App.WithServiceAsync<BlobMaintenance>(service => service.SweepAsync(CancellationToken.None));

        using var retained = await one.GetAsync(new Uri(avatar.Avatar).AbsolutePath);
        await TestApplication.ExpectAsync(retained, HttpStatusCode.OK);

        using var lastRemoved = await two.DeleteAsync("/api/v1/me/avatar");
        await TestApplication.ExpectAsync(lastRemoved, HttpStatusCode.OK);

        await App.WithDbAsync(db => db.BlobCleanup.Where(item => item.Reference == reference)
            .ExecuteUpdateAsync(setters => setters.SetProperty(item => item.DueAt, DateTimeOffset.UtcNow.AddSeconds(-1))));
        await App.WithServiceAsync<BlobMaintenance>(service => service.SweepAsync(CancellationToken.None));

        using var deleted = await one.GetAsync(new Uri(avatar.Avatar).AbsolutePath);
        await TestApplication.ExpectAsync(deleted, HttpStatusCode.NotFound);
    }
}
