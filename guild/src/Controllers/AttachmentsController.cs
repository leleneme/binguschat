// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Net.Http.Headers;
using System.Text;
using Binguschat.Guild.Configuration;
using Binguschat.Guild.Http;
using Binguschat.Guild.Models.Responses;
using Binguschat.Guild.Services.Attachments;
using Microsoft.AspNetCore.Http.Features;
using Microsoft.AspNetCore.Mvc;

namespace Binguschat.Guild.Controllers;

public sealed class AttachmentsController(AttachmentService attachments, AppConfig config) : MemberControllerBase
{
    /// <summary>
    /// Uploads a file as the raw request body, with its name in <c>filename</c>. The file stays private to
    /// you until attached to a message, and expires after an hour if never sent.
    /// </summary>
    [HttpPost("api/v1/attachments")]
    [ProducesResponseType<AttachmentResponse>(StatusCodes.Status201Created)]
    public async Task<IActionResult> UploadAsync([FromQuery] string? filename, CancellationToken cancellationToken)
    {
        // The service enforces the configured limit while streaming; lift Kestrel's small default for this route.
        if (HttpContext.Features.Get<IHttpMaxRequestBodySizeFeature>() is { IsReadOnly: false } limit)
        {
            limit.MaxRequestBodySize = config.Attachments.MaxUploadBytes + 1;
        }

        var result = await attachments.UploadAsync(MemberId, filename, Request.Body, cancellationToken);

        return result.Failure is { } failure
            ? ApiResults.Failure(HttpContext, failure)
            : StatusCode(StatusCodes.Status201Created, result.Value);
    }

    /// <summary>
    /// Downloads an attachment. Requires an active member's session. Images are shown inline; every other
    /// file is a download. Responses are sandboxed so no attachment can run as a page.
    /// </summary>
    [HttpGet("attachments/{id:guid}")]
    public async Task<IActionResult> DownloadAsync(Guid id, CancellationToken cancellationToken)
    {
        if (await attachments.OpenAsync(MemberId, id, cancellationToken) is not { } file)
        {
            return ApiResults.Failure(HttpContext, AttachmentService.NotFound);
        }

        var attachment = file.Attachment;
        bool image = attachment.ContentType.StartsWith("image/", StringComparison.Ordinal);

        Response.Headers.ContentDisposition = new ContentDispositionHeaderValue(image ? "inline" : "attachment")
        {
            FileName = $"\"{AsciiFallback(attachment.Filename)}\"",
            FileNameStar = attachment.Filename
        }.ToString();

        Protect();
        return File(file.Content, attachment.ContentType, enableRangeProcessing: true);
    }

    /// <summary>
    /// Sets the thumbnail of your own unsent video: a JPEG as the raw request body, which the guild makes
    /// again at its own size. The first one stays.
    /// </summary>
    [HttpPut("api/v1/attachments/{id:guid}/thumbnail")]
    [RequestSizeLimit(ThumbnailProcessor.MaxUploadBytes)]
    [ProducesResponseType(StatusCodes.Status204NoContent)]
    public async Task<IActionResult> SetThumbnailAsync(Guid id, CancellationToken cancellationToken) =>
        await attachments.SetThumbnailAsync(MemberId, id, Request.Body, cancellationToken) is { } failure
            ? ApiResults.Failure(HttpContext, failure)
            : NoContent();

    /// <summary>Downloads a video's thumbnail, for whoever can download the video.</summary>
    [HttpGet("attachments/{id:guid}/thumbnail")]
    public async Task<IActionResult> ThumbnailAsync(Guid id, CancellationToken cancellationToken)
    {
        if (await attachments.OpenThumbnailAsync(MemberId, id, cancellationToken) is not { } content)
        {
            return ApiResults.Failure(HttpContext, AttachmentService.NotFound);
        }

        Protect();
        return File(content, "image/jpeg");
    }

    private void Protect()
    {
        Response.Headers.ContentSecurityPolicy = "default-src 'none'; sandbox";
        Response.Headers["Cross-Origin-Resource-Policy"] = "same-origin";

        // Contents never change, but only the authenticated client may keep a copy.
        Response.Headers.CacheControl = "private, max-age=86400, immutable";
    }

    private static string AsciiFallback(string filename)
    {
        var builder = new StringBuilder();

        foreach (char character in filename)
        {
            builder.Append(character is >= ' ' and < (char)127 and not '"' and not '\\' ? character : '_');
        }

        return builder.ToString();
    }
}
