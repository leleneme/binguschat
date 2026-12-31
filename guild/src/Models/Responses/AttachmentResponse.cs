// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

namespace Binguschat.Guild.Models.Responses;

/// <summary>
/// An attachment. <c>Url</c> requires the bearer session of an active member; nothing is public.
/// <c>Width</c> and <c>Height</c> are set only for images and videos. <c>Hash</c> is the content's SHA-256 in
/// lowercase hex, missing for old uploads; <c>ThumbnailHash</c> is that of a video's thumbnail, if it has one.
/// </summary>
public sealed record AttachmentResponse(
    Guid Id,
    string Filename,
    long Size,
    string Url,
    int? Width,
    int? Height,
    string ContentType,
    string? Hash,
    string? ThumbnailHash);
