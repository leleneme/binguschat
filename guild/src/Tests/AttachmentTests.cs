// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Net;
using System.Net.Http.Json;
using System.Text;
using Binguschat.Guild.Models.Responses;
using Binguschat.Guild.Services.Attachments;
using Xunit;

namespace Binguschat.Guild.Tests;

public sealed class AttachmentTests
{
    private static TestApplication App => TestProgram.App;

    [Fact]
    public async Task Images_are_detected_from_bytes_and_only_members_can_download_them()
    {
        var channel = await App.ChannelAsync("attachments-images");
        var uploader = await App.JoinAsync();
        var viewer = await App.JoinAsync();

        var upload = await UploadAsync(uploader.Token, TestApplication.Png(2, 3), "photo.png", "text/html");
        Assert.Equal(("image/png", 2, 3, "photo.png"), (upload.ContentType, upload.Width, upload.Height, upload.Filename));
        Assert.Equal($"{TestApplication.Origin}/attachments/{upload.Id}", upload.Url);

        // Pending: only the uploader can see it.
        await ExpectDownloadAsync(uploader.Token, upload.Id, HttpStatusCode.OK);
        await ExpectDownloadAsync(viewer.Token, upload.Id, HttpStatusCode.NotFound);

        using (var sent = await App.SendAsync(uploader.Token, channel, null, attachments: [upload.Id]))
        {
            await TestApplication.ExpectAsync(sent, HttpStatusCode.Created);
            var message = (await sent.Content.ReadFromJsonAsync<MessageResponse>(TestApplication.JsonOptions))!;
            Assert.Null(message.Content);
            Assert.Equal(upload.Id, Assert.Single(message.Attachments).Id);
        }

        // Sent: every member can download it, inline and sandboxed.
        using var download = await App.Client(viewer.Token).GetAsync($"/attachments/{upload.Id}");
        await TestApplication.ExpectAsync(download, HttpStatusCode.OK);
        Assert.Equal("image/png", download.Content.Headers.ContentType!.MediaType);
        Assert.Equal("inline", download.Content.Headers.ContentDisposition!.DispositionType);
        Assert.Equal("default-src 'none'; sandbox", download.Headers.GetValues("Content-Security-Policy").Single());
        Assert.Equal("nosniff", download.Headers.GetValues("X-Content-Type-Options").Single());
        Assert.Equal(TestApplication.Png(2, 3), await download.Content.ReadAsByteArrayAsync());

        // Nothing is public: no session, no file.
        using (var anonymous = await App.Client().GetAsync($"/attachments/{upload.Id}"))
        {
            await TestApplication.ExpectAsync(anonymous, HttpStatusCode.Unauthorized, "invalid_session");
        }

        // Former members lose access with their session.
        using (var leave = await App.Client(viewer.Token).DeleteAsync("/api/v1/members/me"))
        {
            await TestApplication.ExpectAsync(leave, HttpStatusCode.NoContent);
        }

        await ExpectDownloadAsync(viewer.Token, upload.Id, HttpStatusCode.Unauthorized);
    }

    [Fact]
    public async Task Anything_else_is_a_forced_download_with_a_clean_name()
    {
        var member = await App.JoinAsync();
        var html = Encoding.UTF8.GetBytes("<svg onload=alert(1)><script>alert(1)</script></svg>");

        // A path and a right-to-left override ("gpj.exe" displays as "exe.jpg") are both removed.
        var upload = await UploadAsync(member.Token, html, "../../evil‮gpj.svg", "image/svg+xml");
        Assert.Equal((AttachmentInspector.Binary, (int?)null, "evilgpj.svg"), (upload.ContentType, upload.Width, upload.Filename));

        using var download = await App.Client(member.Token).GetAsync($"/attachments/{upload.Id}");
        await TestApplication.ExpectAsync(download, HttpStatusCode.OK);
        Assert.Equal("application/octet-stream", download.Content.Headers.ContentType!.MediaType);
        Assert.Equal("attachment", download.Content.Headers.ContentDisposition!.DispositionType);
        Assert.Equal("evilgpj.svg", download.Content.Headers.ContentDisposition.FileNameStar);
    }

    [Fact]
    public async Task Uploads_can_only_be_attached_once_by_their_uploader()
    {
        var channel = await App.ChannelAsync("attachments-rules");
        var owner = await App.JoinAsync();
        var other = await App.JoinAsync();
        var upload = await UploadAsync(owner.Token, TestApplication.Png(1, 1), "a.png");

        using (var stolen = await App.SendAsync(other.Token, channel, "mine now", attachments: [upload.Id]))
        {
            await TestApplication.ExpectAsync(stolen, HttpStatusCode.BadRequest, "invalid_attachments");
        }

        var clientId = Guid.NewGuid();

        using (var sent = await App.SendAsync(owner.Token, channel, "with file", clientId, [upload.Id]))
        {
            await TestApplication.ExpectAsync(sent, HttpStatusCode.Created);
        }

        // A retry with the same attachments returns the original; a new message cannot reuse the upload.
        using (var retry = await App.SendAsync(owner.Token, channel, "with file", clientId, [upload.Id]))
        {
            await TestApplication.ExpectAsync(retry, HttpStatusCode.OK);
        }

        using (var reused = await App.SendAsync(owner.Token, channel, "again", attachments: [upload.Id]))
        {
            await TestApplication.ExpectAsync(reused, HttpStatusCode.BadRequest, "invalid_attachments");
        }
    }

    [Fact]
    public async Task Deleting_a_message_stops_serving_its_files_and_cleanup_removes_them()
    {
        var channel = await App.ChannelAsync("attachments-delete");
        var member = await App.JoinAsync();
        var upload = await UploadAsync(member.Token, TestApplication.Png(4, 4), "gone.png");

        using var sent = await App.SendAsync(member.Token, channel, "temporary", attachments: [upload.Id]);
        var message = (await sent.Content.ReadFromJsonAsync<MessageResponse>(TestApplication.JsonOptions))!;

        using (var deleted = await App.Client(member.Token).DeleteAsync($"/api/v1/channels/{channel}/messages/{message.Id}"))
        {
            await TestApplication.ExpectAsync(deleted, HttpStatusCode.NoContent);
        }

        await ExpectDownloadAsync(member.Token, upload.Id, HttpStatusCode.NotFound);

        // The row is marked deleted at once; the file itself stays until the cleanup worker runs.
        var storage = App.Application.Services.GetRequiredService<AttachmentStorage>();

        using (var before = storage.Open(upload.Id))
        {
            Assert.NotNull(before);
        }

        await App.Application.Services.GetRequiredService<AttachmentCleanupWorker>().RunOnceAsync(CancellationToken.None);
        Assert.Null(storage.Open(upload.Id));
    }

    [Fact]
    public void Truncated_or_zero_sized_images_are_not_images()
    {
        Assert.Equal(AttachmentInspector.Binary, AttachmentInspector.Inspect(TestApplication.Png(0, 5)).ContentType);
        Assert.Equal(AttachmentInspector.Binary, AttachmentInspector.Inspect(TestApplication.Png(5, 5)[..20]).ContentType);
        Assert.Equal(AttachmentInspector.Binary, AttachmentInspector.Inspect([0xFF, 0xD8, 0xFF, 0xDA, 0, 2]).ContentType);
    }

    [Fact]
    public async Task Videos_are_detected_from_bytes_and_served_as_downloads()
    {
        var member = await App.JoinAsync();

        var upload = await UploadAsync(member.Token, IsoMedia("isom"), "clip.txt", "text/plain");
        Assert.Equal(("video/mp4", (int?)null, (int?)null), (upload.ContentType, upload.Width, upload.Height));

        using var download = await App.Client(member.Token).GetAsync($"/attachments/{upload.Id}");
        await TestApplication.ExpectAsync(download, HttpStatusCode.OK);
        Assert.Equal("video/mp4", download.Content.Headers.ContentType!.MediaType);
        Assert.Equal("attachment", download.Content.Headers.ContentDisposition!.DispositionType);
        Assert.Equal("default-src 'none'; sandbox", download.Headers.GetValues("Content-Security-Policy").Single());
    }

    [Fact]
    public void Each_video_container_has_its_type()
    {
        Assert.Equal("video/mp4", AttachmentInspector.Inspect(IsoMedia("mp42")).ContentType);
        Assert.Equal("video/mp4", AttachmentInspector.Inspect(IsoMedia("3gp6")).ContentType);
        Assert.Equal("video/quicktime", AttachmentInspector.Inspect(IsoMedia("qt  ")).ContentType);
        Assert.Equal("video/webm", AttachmentInspector.Inspect(Matroska("webm")).ContentType);
        Assert.Equal("video/matroska", AttachmentInspector.Inspect(Matroska("matroska")).ContentType);
        Assert.Equal("video/vnd.avi", AttachmentInspector.Inspect("RIFF\0\0\0\0AVI LIST"u8).ContentType);
    }

    [Fact]
    public void Pictures_audio_and_truncated_files_are_not_videos()
    {
        foreach (var brand in new[] { "heic", "avif", "mif1", "M4A " })
        {
            Assert.Equal(AttachmentInspector.Binary, AttachmentInspector.Inspect(IsoMedia(brand)).ContentType);
        }

        Assert.Equal(AttachmentInspector.Binary, AttachmentInspector.Inspect("RIFF\0\0\0\0WAVEfmt "u8).ContentType);
        Assert.Equal(AttachmentInspector.Binary, AttachmentInspector.Inspect(IsoMedia("isom")[..10]).ContentType);
        Assert.Equal(AttachmentInspector.Binary, AttachmentInspector.Inspect(Matroska("other")).ContentType);

        // Cut anywhere, a header is refused rather than read past its end.
        var webm = Matroska("webm");

        for (int length = 0; length < webm.Length; length++)
        {
            Assert.Equal(AttachmentInspector.Binary, AttachmentInspector.Inspect(webm.AsSpan(0, length)).ContentType);
        }

        // The DocType's ID as the last bytes looked at.
        var late = new byte[64];
        new byte[] { 0x1A, 0x45, 0xDF, 0xA3 }.CopyTo(late, 0);
        new byte[] { 0x42, 0x82 }.CopyTo(late, 62);
        Assert.Equal(AttachmentInspector.Binary, AttachmentInspector.Inspect(late).ContentType);
    }

    private static byte[] IsoMedia(string brand) =>
        [0, 0, 0, 0x18, .. "ftyp"u8, .. Encoding.ASCII.GetBytes(brand), 0, 0, 2, 0, .. "isommp41"u8];

    private static byte[] Matroska(string format)
    {
        byte[] start = [0x1A, 0x45, 0xDF, 0xA3, 0x9F, 0x42, 0x86, 0x81, 1, 0x42, 0x82, (byte)(0x80 | format.Length), .. Encoding.ASCII.GetBytes(format)];
        return [.. start, .. new byte[64 - start.Length]];
    }

    private static async Task<AttachmentResponse> UploadAsync(string token, byte[] content, string filename, string contentType = "image/png")
    {
        using var response = await App.UploadAsync(token, content, filename, contentType);
        await TestApplication.ExpectAsync(response, HttpStatusCode.Created);
        return (await response.Content.ReadFromJsonAsync<AttachmentResponse>(TestApplication.JsonOptions))!;
    }

    private static async Task ExpectDownloadAsync(string token, Guid id, HttpStatusCode status)
    {
        using var response = await App.Client(token).GetAsync($"/attachments/{id}");
        Assert.Equal(status, response.StatusCode);
    }
}
