// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

namespace Binguschat.Guild.Database.Models;

/// <summary>
/// An uploaded file. Pending (no message) until its uploader attaches it to a message; pending uploads
/// expire. Attachments with the same content share one stored file; <see cref="Filename"/> is metadata.
/// </summary>
public sealed class Attachment
{
    public Guid Id { get; set; } = Guid.NewGuid();
    public Guid UploaderMemberId { get; set; }
    public Guid? MessageId { get; set; }
    public Guid? ChannelId { get; set; }

    public string Filename { get; set; } = "";

    // Detected from the file's bytes, never taken from the upload: an image type or application/octet-stream.
    public string ContentType { get; set; } = "application/octet-stream";
    public long Size { get; set; }

    // SHA-256 of the content in lowercase hex. Null for uploads older than the column.
    public string? Hash { get; set; }

    public int? Width { get; set; }
    public int? Height { get; set; }

    // SHA-256 of a video's thumbnail, which is stored like any other content.
    public string? ThumbnailHash { get; set; }

    public DateTimeOffset CreatedAt { get; set; } = DateTimeOffset.UtcNow;
    public DateTimeOffset? DeletedAt { get; set; }
}
