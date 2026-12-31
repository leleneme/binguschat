// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

namespace Binguschat.Guild.Models.Responses;

/// <summary>
/// The preview of a link in a message. <c>Url</c> is the link as written; the rest is what its page says, as
/// plain text. Media URLs are HTTPS and on the page's own servers, never the guild's.
/// </summary>
public sealed record EmbedResponse(
    string Url,
    string SiteName,
    string? Title,
    string? Description,
    EmbedImageResponse? Image,
    EmbedVideoResponse? Video,
    DateTimeOffset? PublishedAt);

public sealed record EmbedImageResponse(string Url, int? Width, int? Height);

/// <summary>A video file, not a page that plays one.</summary>
public sealed record EmbedVideoResponse(string Url, string ContentType, int? Width, int? Height);

/// <summary>The data of a <c>message.embeds_updated</c> event: the embeds of a message at <c>Revision</c>.</summary>
public sealed record MessageEmbedsEventData(Guid MessageId, int Revision, IReadOnlyList<EmbedResponse> Embeds);
