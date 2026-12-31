// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Collections.Concurrent;
using System.Text.Json;
using System.Threading.RateLimiting;
using Binguschat.Guild.Configuration;
using Binguschat.Guild.Database;
using Binguschat.Guild.Database.Models;
using Binguschat.Guild.Models.Responses;
using Binguschat.Guild.Services.Core;
using Microsoft.EntityFrameworkCore;

namespace Binguschat.Guild.Services.Embeds;

/// <summary>
/// The previews of links, each page read once however often it is shared: answers, including that there is no
/// preview, are kept by canonical URL.
/// </summary>
public sealed class EmbedCache(IServiceScopeFactory scopes, EmbedFetcher fetcher, AppConfig config, TimeProvider time) : IDisposable
{
    /// <summary>New pages one member can have the guild read per minute; past it their links get no preview.</summary>
    public const int MaxPagesPerMemberPerMinute = 10;

    private readonly ConcurrentDictionary<string, Lazy<Task<EmbedResponse?>>> loading = new(StringComparer.Ordinal);

    private readonly PartitionedRateLimiter<Guid> members = PartitionedRateLimiter.Create<Guid, Guid>(member =>
        RateLimitPartition.GetFixedWindowLimiter(member, _ => new FixedWindowRateLimiterOptions
        {
            PermitLimit = MaxPagesPerMemberPerMinute,
            Window = TimeSpan.FromMinutes(1)
        }));

    public async Task<EmbedResponse?> FindAsync(EmbedLink link, Guid memberId, CancellationToken cancellationToken)
    {
        // Messages with the same link at the same time wait for one answer.
        var entry = loading.GetOrAdd(link.Key, _ => new Lazy<Task<EmbedResponse?>>(() => LoadAsync(link, memberId, cancellationToken)));

        try
        {
            return await entry.Value is { } embed ? embed with { Url = link.Url } : null;
        }
        finally
        {
            loading.TryRemove(KeyValuePair.Create(link.Key, entry));
        }
    }

    private async Task<EmbedResponse?> LoadAsync(EmbedLink link, Guid memberId, CancellationToken cancellationToken)
    {
        await using var scope = scopes.CreateAsyncScope();
        var db = scope.ServiceProvider.GetRequiredService<GuildDbContext>();
        var cached = await db.LinkPreviews.SingleOrDefaultAsync(item => item.Key == link.Key, cancellationToken);

        if (cached is not null && cached.ExpiresAt > time.GetUtcNow())
        {
            return EmbedOf(cached);
        }

        using var lease = members.AttemptAcquire(memberId);

        if (!lease.IsAcquired || await fetcher.FetchAsync(link.Canonical, cancellationToken) is not { } fetched)
        {
            return EmbedOf(cached);
        }

        if (cached is null)
        {
            cached = new LinkPreview { Key = link.Key };
            db.LinkPreviews.Add(cached);
        }

        // An old preview is better than none while its site has trouble.
        if (fetched.RetryAfter is null || cached.Data is null)
        {
            cached.Data = fetched.Embed is null ? null : JsonSerializer.Serialize(fetched.Embed, StrictJson.Extensible);
        }

        cached.ExpiresAt = time.GetUtcNow() + (fetched.RetryAfter ?? TimeSpan.FromHours(config.Embeds.CacheHours));
        await db.SaveChangesAsync(cancellationToken);

        return EmbedOf(cached);
    }

    private static EmbedResponse? EmbedOf(LinkPreview? preview) =>
        preview?.Data is { } data ? JsonSerializer.Deserialize<EmbedResponse>(data, StrictJson.Extensible) : null;

    public void Dispose() => members.Dispose();
}
