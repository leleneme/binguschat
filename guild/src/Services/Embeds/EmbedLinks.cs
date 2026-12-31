// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Security.Cryptography;
using System.Text;
using System.Text.RegularExpressions;

namespace Binguschat.Guild.Services.Embeds;

/// <summary>
/// A link in a message: <c>Url</c> as written and <c>Canonical</c>, which is the same for the different ways
/// to write a link to one page.
/// </summary>
public sealed record EmbedLink(string Url, Uri Canonical)
{
    public string Key { get; } = Convert.ToHexStringLower(SHA256.HashData(Encoding.UTF8.GetBytes(Canonical.AbsoluteUri)));
}

/// <summary>Finds the links of a message that get a preview.</summary>
public static partial class EmbedLinks
{
    public const int MaxPerMessage = 4;
    public const int MaxUrlLength = 2048;

    private static readonly string[] ImageEndings = [".png", ".jpg", ".jpeg", ".gif", ".webp", ".avif", ".svg"];

    private static readonly HashSet<string> TrackingParameters = new(StringComparer.OrdinalIgnoreCase)
    {
        "fbclid", "gclid", "dclid", "msclkid", "yclid", "twclid", "ttclid", "igsh", "igshid", "mc_cid", "mc_eid", "ref_src", "ref_url"
    };

    private static readonly HashSet<string> XHosts = new(StringComparer.Ordinal)
    {
        "x.com", "www.x.com", "mobile.x.com", "twitter.com", "www.twitter.com", "mobile.twitter.com"
    };

    private static readonly HashSet<string> YouTubeHosts = new(StringComparer.Ordinal)
    {
        "youtube.com", "www.youtube.com", "m.youtube.com", "music.youtube.com"
    };

    /// <summary>
    /// The first links in the text, one per page. Links in code, in spoilers and behind a text of their own
    /// get no preview, and neither do links to images, which clients show themselves.
    /// </summary>
    public static IReadOnlyList<EmbedLink> In(string? content)
    {
        if (content is null || !content.Contains("://", StringComparison.Ordinal))
        {
            return [];
        }

        var links = new List<EmbedLink>();

        foreach (Match match in UrlPattern().Matches(HiddenPattern().Replace(content, " ")))
        {
            var url = TrimSentence(match.Value);

            if (Canonicalize(url) is { } canonical && !links.Any(link => link.Canonical == canonical))
            {
                links.Add(new EmbedLink(url, canonical));
            }

            if (links.Count == MaxPerMessage)
            {
                break;
            }
        }

        return links;
    }

    /// <summary>
    /// The one address of a page: HTTPS, without fragment or tracking parameters. Null for anything that is
    /// not a public web page.
    /// </summary>
    public static Uri? Canonicalize(string url)
    {
        if (url.Length > MaxUrlLength || !Uri.TryCreate(url, UriKind.Absolute, out var parsed) ||
            parsed.Scheme is not ("http" or "https") || !parsed.IsDefaultPort || parsed.UserInfo.Length > 0 ||
            parsed.HostNameType != UriHostNameType.Dns || !parsed.IdnHost.Contains('.') ||
            ImageEndings.Any(ending => parsed.AbsolutePath.EndsWith(ending, StringComparison.OrdinalIgnoreCase)))
        {
            return null;
        }

        if (XPostId(parsed) is { } post)
        {
            return new Uri($"https://x.com/i/status/{post}");
        }

        if (YouTubeVideoId(parsed) is { } video)
        {
            return new Uri($"https://www.youtube.com/watch?v={video}");
        }

        var parameters = parsed.Query.TrimStart('?').Split('&', StringSplitOptions.RemoveEmptyEntries).Where(parameter =>
        {
            var name = parameter.Split('=', 2)[0];
            return !TrackingParameters.Contains(name) && !name.StartsWith("utm_", StringComparison.OrdinalIgnoreCase);
        });

        var query = string.Join('&', parameters);
        var canonical = $"https://{parsed.IdnHost.ToLowerInvariant()}{parsed.AbsolutePath}{(query.Length > 0 ? "?" + query : "")}";
        return Uri.TryCreate(canonical, UriKind.Absolute, out var page) ? page : null;
    }

    /// <summary>The post a link to X points to, if it is one.</summary>
    public static string? XPostId(Uri url) =>
        XHosts.Contains(url.IdnHost) && XPostPattern().Match(url.AbsolutePath) is { Success: true } match ? match.Groups[1].Value : null;

    private static string? YouTubeVideoId(Uri url)
    {
        var candidate = url.IdnHost == "youtu.be" ? url.AbsolutePath.Trim('/')
            : !YouTubeHosts.Contains(url.IdnHost) ? null
            : url.AbsolutePath == "/watch" ? url.Query.TrimStart('?').Split('&').FirstOrDefault(item => item.StartsWith("v=", StringComparison.Ordinal))?[2..]
            : YouTubePathPattern().Match(url.AbsolutePath) is { Success: true } match ? match.Groups[1].Value
            : null;

        return candidate is not null && YouTubeIdPattern().IsMatch(candidate) ? candidate : null;
    }

    // Punctuation after a link belongs to the sentence, as does a closing bracket nothing opened.
    private static string TrimSentence(string url)
    {
        while (url.Length > 0)
        {
            char last = url[^1];

            bool sentence = ".,;:!?'\"*_~|".Contains(last);
            bool unopened = (last == ')' && url.Count(c => c == ')') > url.Count(c => c == '(')) ||
                (last == ']' && url.Count(c => c == ']') > url.Count(c => c == '['));

            if (!sentence && !unopened)
            {
                break;
            }

            url = url[..^1];
        }

        return url;
    }

    [GeneratedRegex(@"(?<![\p{L}\p{N}])https?://[^\s<>]+", RegexOptions.IgnoreCase | RegexOptions.CultureInvariant)]
    private static partial Regex UrlPattern();

    // Code blocks, code, spoilers, and the address of [text](address).
    [GeneratedRegex(@"```.*?```|`[^`\n]*`|\|\|.*?\|\||\]\([^)\s]*\)", RegexOptions.Singleline | RegexOptions.CultureInvariant | RegexOptions.NonBacktracking)]
    private static partial Regex HiddenPattern();

    [GeneratedRegex(@"^/(?:i/web|[^/]+)/status(?:es)?/(\d{1,20})(?:/|$)", RegexOptions.CultureInvariant)]
    private static partial Regex XPostPattern();

    [GeneratedRegex(@"^/(?:shorts|live|embed)/([^/]+)/?$", RegexOptions.CultureInvariant)]
    private static partial Regex YouTubePathPattern();

    [GeneratedRegex(@"^[A-Za-z0-9_-]{11}$", RegexOptions.CultureInvariant)]
    private static partial Regex YouTubeIdPattern();
}
