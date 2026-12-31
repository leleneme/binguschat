// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

namespace Binguschat.Guild.Models.Responses;

/// <summary>
/// An attachment. <c>Url</c> requires the bearer session of an active member; nothing is public.
/// <c>Width</c> and <c>Height</c> are set only for images. <c>Hash</c> is the content's SHA-256 in
/// lowercase hex, missing for old uploads.
/// </summary>
public sealed record AttachmentResponse(
    Guid Id,
    string Filename,
    long Size,
    string Url,
    int? Width,
    int? Height,
    string ContentType,
    string? Hash);
