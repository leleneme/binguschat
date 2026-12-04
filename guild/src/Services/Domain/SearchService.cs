// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Guild.Database;
using Binguschat.Guild.Http;
using Binguschat.Guild.Models;
using Binguschat.Guild.Models.Responses;
using Microsoft.EntityFrameworkCore;

namespace Binguschat.Guild.Services.Domain;

/// <summary>Message search filters. Every filter is optional; given filters must all match.</summary>
public sealed record MessageSearch(
    string? Text,
    IReadOnlyList<Guid> Authors,
    IReadOnlyList<Guid> Channels,
    IReadOnlyList<Guid> Mentions,
    string? Has,
    DateTimeOffset? From,
    DateTimeOffset? Until,
    long? Before,
    int Limit);

public sealed class SearchService(GuildDbContext db, GuildAdministration administration, ChannelAccess access, MessageService messages)
{
    public const int MaxPageSize = 50;
    public const int MaxTextLength = 200;
    public const int MaxFilterValues = 10;

    public static readonly ApiFailure InvalidSearch = new(422, "invalid_search",
        $"Text is limited to {MaxTextLength} characters, each ID filter to {MaxFilterValues} values, has to attachment or image, and from must precede until");

    /// <summary>
    /// Searches messages, newest first, in channels the member can view and read. Text matches whole words
    /// in any language (no stemming) and supports "quoted phrases", OR and -exclusions. Page with
    /// <c>before</c> set to the last result's cursor.
    /// </summary>
    public async Task<Outcome<IReadOnlyList<MessageResponse>>> SearchAsync(
        Guid memberId, MessageSearch search, CancellationToken cancellationToken)
    {
        if (!Valid(search))
        {
            return Outcome<IReadOnlyList<MessageResponse>>.Fail(InvalidSearch);
        }

        if (await administration.LoadActorAsync(memberId, cancellationToken) is not { } actor)
        {
            return Outcome<IReadOnlyList<MessageResponse>>.Fail(GuildSessionService.InvalidSession);
        }

        // Permissions first: only readable channels are ever searched, whatever the filters ask for.
        var permissions = await access.ForMemberAsync(actor.MemberId, cancellationToken);
        var named = permissions.Where(entry => entry.Value.ViewChannel && search.Channels.Contains(entry.Key)).Select(entry => entry.Key).ToList();

        if (named.Count > 0 && await db.Channels.AnyAsync(channel => named.Contains(channel.Id) && channel.Type == ChannelTypes.Voice, cancellationToken))
        {
            return Outcome<IReadOnlyList<MessageResponse>>.Fail(ChannelService.NotATextChannel);
        }

        var channels = permissions
            .Where(entry => entry.Value is { ViewChannel: true, ReadHistory: true })
            .Select(entry => entry.Key)
            .Where(id => search.Channels.Count == 0 || search.Channels.Contains(id))
            .ToList();

        if (channels.Count == 0)
        {
            return Outcome<IReadOnlyList<MessageResponse>>.Success([]);
        }

        var query = db.Messages.Where(message => channels.Contains(message.ChannelId) && message.DeletedAt == null &&
            message.Kind == MessageKinds.Default);

        if (!string.IsNullOrWhiteSpace(search.Text))
        {
            query = query.Where(message => message.SearchVector.Matches(EF.Functions.WebSearchToTsQuery("simple", search.Text)));
        }

        if (search.Authors.Count > 0)
        {
            query = query.Where(message => search.Authors.Contains(message.AuthorMemberId));
        }

        if (search.Mentions.Count > 0)
        {
            query = query.Where(message => db.MessageMentions.Any(mention =>
                mention.MessageId == message.Id && search.Mentions.Contains(mention.MemberId)));
        }

        if (search.Has is "attachment" or "image")
        {
            bool images = search.Has == "image";

            query = query.Where(message => db.Attachments.Any(attachment =>
                attachment.MessageId == message.Id && attachment.DeletedAt == null && (!images || attachment.Width != null)));
        }

        if (search.From is { } from)
        {
            query = query.Where(message => message.CreatedAt >= from);
        }

        if (search.Until is { } until)
        {
            query = query.Where(message => message.CreatedAt < until);
        }

        if (search.Before is { } before)
        {
            query = query.Where(message => message.CreatedSequence < before);
        }

        var page = await query.OrderByDescending(message => message.CreatedSequence)
            .Take(Math.Clamp(search.Limit, 1, MaxPageSize))
            .ToListAsync(cancellationToken);

        return Outcome<IReadOnlyList<MessageResponse>>.Success(await messages.DescribeAsync(page, actor.MemberId, cancellationToken));
    }

    private static bool Valid(MessageSearch search) =>
        (search.Text is null || (InputRules.ValidUnicode(search.Text) && InputRules.Length(search.Text) <= MaxTextLength)) &&
        search.Authors.Count <= MaxFilterValues && search.Channels.Count <= MaxFilterValues && search.Mentions.Count <= MaxFilterValues &&
        (search.Has is null or "attachment" or "image") &&
        (search.From is null || search.Until is null || search.From < search.Until);
}
