// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Globalization;
using System.Net;
using System.Text;
using Binguschat.Guild.Models.Responses;

namespace Binguschat.Guild.Services.Embeds;

/// <summary>Reads what a page says about itself in its Open Graph tags, with Twitter's tags where those are missing.</summary>
public static class OpenGraph
{
    private const int MaxTags = 500;
    private const int MaxMediaUrl = 2048;
    private const int MaxMediaSide = 20_000;

    /// <summary>The page's preview, or null without a title.</summary>
    public static EmbedResponse? Read(string html, Uri page)
    {
        var tags = Tags(html);

        string? First(params string[] names) => names.Select(name => tags.GetValueOrDefault(name)).FirstOrDefault(value => !string.IsNullOrWhiteSpace(value));

        var title = EmbedText.Line(First("og:title", "twitter:title"), EmbedText.MaxTitle);

        if (title is null)
        {
            return null;
        }

        var image = MediaUrl(First("og:image:secure_url", "og:image", "og:image:url", "twitter:image", "twitter:image:src"), page);
        var video = MediaUrl(First("og:video:secure_url", "og:video", "og:video:url"), page);
        var videoType = VideoType(First("og:video:type"), video);

        return new EmbedResponse(
            page.AbsoluteUri,
            EmbedText.Line(First("og:site_name"), EmbedText.MaxSiteName) ?? SiteOf(page),
            title,
            EmbedText.Paragraph(First("og:description", "twitter:description"), EmbedText.MaxDescription),
            image is null ? null : new EmbedImageResponse(image, Side(First("og:image:width")), Side(First("og:image:height"))),
            video is null || videoType is null
                ? null
                : new EmbedVideoResponse(video, videoType, Side(First("og:video:width")), Side(First("og:video:height"))),
            Time(First("article:published_time", "og:published_time")));
    }

    /// <summary>An absolute HTTPS address for an image or video the page names, or null.</summary>
    public static string? MediaUrl(string? value, Uri page)
    {
        if (value is null || !Uri.TryCreate(page, value.Trim(), out var url) || url.Scheme is not ("http" or "https") ||
            !url.IsDefaultPort || url.UserInfo.Length > 0)
        {
            return null;
        }

        var secure = "https" + url.AbsoluteUri[url.Scheme.Length..];
        return secure.Length <= MaxMediaUrl ? secure : null;
    }

    // Only files: a page that plays the video is not one.
    private static string? VideoType(string? type, string? url)
    {
        if (type is not null)
        {
            var media = type.Split(';')[0].Trim().ToLowerInvariant();
            return media is "video/mp4" or "video/webm" ? media : null;
        }

        var path = url is null ? "" : new Uri(url).AbsolutePath;

        return path.EndsWith(".mp4", StringComparison.OrdinalIgnoreCase) ? "video/mp4"
            : path.EndsWith(".webm", StringComparison.OrdinalIgnoreCase) ? "video/webm"
            : null;
    }

    private static string SiteOf(Uri page) => page.IdnHost.StartsWith("www.", StringComparison.Ordinal) ? page.IdnHost[4..] : page.IdnHost;

    private static int? Side(string? value) =>
        int.TryParse(value, NumberStyles.None, CultureInfo.InvariantCulture, out int side) && side is > 0 and <= MaxMediaSide ? side : null;

    private static DateTimeOffset? Time(string? value) =>
        DateTimeOffset.TryParse(value, CultureInfo.InvariantCulture, DateTimeStyles.AssumeUniversal, out var time) ? time.ToUniversalTime() : null;

    // The page's <meta> tags by name, the first of each. Markup in comments and scripts does not count.
    private static Dictionary<string, string> Tags(string html)
    {
        var tags = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
        int at = 0;

        while (tags.Count < MaxTags && (at = html.IndexOf('<', at)) >= 0)
        {
            if (string.CompareOrdinal(html, at, "<!--", 0, 4) == 0)
            {
                at = html.IndexOf("-->", at + 4, StringComparison.Ordinal);

                if (at < 0)
                {
                    break;
                }

                continue;
            }

            int nameEnd = ++at;

            while (nameEnd < html.Length && (char.IsAsciiLetterOrDigit(html[nameEnd]) || html[nameEnd] == '/'))
            {
                nameEnd++;
            }

            var name = html[at..nameEnd].ToLowerInvariant();
            at = nameEnd;

            if (name == "/head")
            {
                break;
            }

            if (name is "script" or "style" or "noscript" or "template" or "title")
            {
                at = html.IndexOf("</" + name, at, StringComparison.OrdinalIgnoreCase);

                if (at < 0)
                {
                    break;
                }

                at++;
                continue;
            }

            if (name != "meta")
            {
                continue;
            }

            var attributes = Attributes(html, ref at);

            if (attributes.GetValueOrDefault("content") is { } content)
            {
                foreach (var key in new[] { attributes.GetValueOrDefault("property"), attributes.GetValueOrDefault("name") })
                {
                    if (!string.IsNullOrWhiteSpace(key))
                    {
                        // Twice: some sites escape text that was escaped already.
                        tags.TryAdd(key.Trim(), WebUtility.HtmlDecode(WebUtility.HtmlDecode(content)));
                    }
                }
            }
        }

        return tags;
    }

    private static Dictionary<string, string> Attributes(string html, ref int at)
    {
        var attributes = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);

        while (at < html.Length && html[at] != '>')
        {
            if (char.IsWhiteSpace(html[at]) || html[at] is '/' or '=')
            {
                at++;
                continue;
            }

            int start = at;

            while (at < html.Length && !char.IsWhiteSpace(html[at]) && html[at] is not ('=' or '>' or '/'))
            {
                at++;
            }

            var name = html[start..at];

            while (at < html.Length && char.IsWhiteSpace(html[at]))
            {
                at++;
            }

            if (at >= html.Length || html[at] != '=')
            {
                attributes.TryAdd(name, "");
                continue;
            }

            at++;

            while (at < html.Length && char.IsWhiteSpace(html[at]))
            {
                at++;
            }

            if (at >= html.Length)
            {
                break;
            }

            int end;

            if (html[at] is '"' or '\'')
            {
                char quote = html[at++];
                end = html.IndexOf(quote, at);
            }
            else
            {
                end = html.AsSpan(at).IndexOfAny(" \t\r\n>");
                end = end < 0 ? -1 : at + end;
            }

            // An unfinished value: the rest of the page was cut off.
            if (end < 0)
            {
                at = html.Length;
                break;
            }

            attributes.TryAdd(name, html[at..end]);
            at = html[end] == '>' ? end : end + 1;
        }

        return attributes;
    }
}

/// <summary>Text from other sites, made safe to show: no control or direction characters, and never too long.</summary>
public static class EmbedText
{
    public const int MaxSiteName = 100;
    public const int MaxTitle = 256;
    public const int MaxDescription = 1000;

    private const int ZeroWidthJoiner = 0x200D;

    public static string? Line(string? text, int max) => Clean(text, max, keepLines: false);

    public static string? Paragraph(string? text, int max) => Clean(text, max, keepLines: true);

    private static string? Clean(string? text, int max, bool keepLines)
    {
        if (text is null)
        {
            return null;
        }

        var cleaned = new StringBuilder();
        int length = 0;
        int lines = 0;
        bool space = false;

        foreach (var rune in text.EnumerateRunes())
        {
            if (rune.Value == '\n' && keepLines)
            {
                lines++;
                continue;
            }

            if (Rune.IsWhiteSpace(rune))
            {
                space = true;
                continue;
            }

            if (Rune.GetUnicodeCategory(rune) is UnicodeCategory.Control or UnicodeCategory.Format or UnicodeCategory.PrivateUse
                    or UnicodeCategory.OtherNotAssigned && rune.Value != ZeroWidthJoiner)
            {
                continue;
            }

            if (length > 0 && (lines > 0 || space))
            {
                cleaned.Append(lines > 0 ? new string('\n', Math.Min(lines, 2)) : " ");
                length++;
            }

            lines = 0;
            space = false;

            if (length >= max - 1)
            {
                return cleaned.ToString().TrimEnd() + "…";
            }

            cleaned.Append(rune);
            length++;
        }

        return length == 0 ? null : cleaned.ToString();
    }
}
