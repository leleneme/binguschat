// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Text.Json;
using System.Text.Json.Serialization;
using Binguschat.Guild.Models.Responses;

namespace Binguschat.Guild.Services.Embeds;

/// <summary>Posts on X, as FxEmbed's API describes them.</summary>
public static class XPost
{
    private static readonly JsonSerializerOptions Options = new()
    {
        PropertyNamingPolicy = JsonNamingPolicy.SnakeCaseLower,
        NumberHandling = JsonNumberHandling.AllowReadingFromString
    };

    /// <summary>The post's preview, or null when it is private, deleted or unknown.</summary>
    public static EmbedResponse? Read(JsonElement answer)
    {
        if (answer.Deserialize<Answer>(Options) is not { Code: 200, Status: { Url: { } link, Author: { } author } status } ||
            !Uri.TryCreate(link, UriKind.Absolute, out var page))
        {
            return null;
        }

        var video = status.Media?.Videos?.FirstOrDefault();
        var photo = status.Media?.Photos?.FirstOrDefault();

        var picture = video is not null ? OpenGraph.MediaUrl(video.ThumbnailUrl, page) : OpenGraph.MediaUrl(photo?.Url, page);
        var shown = video ?? photo;
        var file = OpenGraph.MediaUrl(video?.Url, page);

        return new EmbedResponse(
            link,
            "X",
            EmbedText.Line($"{author.Name} (@{author.ScreenName})", EmbedText.MaxTitle),
            EmbedText.Paragraph(status.Text, EmbedText.MaxDescription),
            picture is null ? null : new EmbedImageResponse(picture, Side(shown?.Width), Side(shown?.Height)),
            file is null || video?.Format != "video/mp4" ? null : new EmbedVideoResponse(file, video.Format, Side(video.Width), Side(video.Height)),
            status.CreatedTimestamp is > 0 and < 253402300800 ? DateTimeOffset.FromUnixTimeSeconds(status.CreatedTimestamp.Value) : null);
    }

    private static int? Side(int? side) => side is > 0 ? side : null;

    private sealed record Answer(int Code, Post? Status);

    private sealed record Post(string? Url, string? Text, Author? Author, long? CreatedTimestamp, Media? Media);

    private sealed record Author(string? Name, string? ScreenName);

    private sealed record Media(IReadOnlyList<File>? Photos, IReadOnlyList<File>? Videos);

    private sealed record File(string? Url, string? ThumbnailUrl, int? Width, int? Height, string? Format);
}
