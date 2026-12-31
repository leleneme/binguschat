// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Guild.Configuration;
using Binguschat.Guild.Database;
using Binguschat.Guild.Database.Models;
using Binguschat.Guild.Http;
using Binguschat.Guild.Models;
using Binguschat.Guild.Models.Responses;
using Binguschat.Guild.Services.Domain;
using Microsoft.EntityFrameworkCore;

namespace Binguschat.Guild.Services.Attachments;

public sealed record AttachmentFile(Attachment Attachment, Stream Content);

public sealed class AttachmentService(
    GuildDbContext db, GuildAdministration administration, AttachmentStorage storage, ThumbnailProcessor thumbnails,
    UploadGates gates, AppConfig config)
{
    public const int MaxPending = 10;
    public const int MaxUploadsPerMinute = 10;
    public const int MaxPerMessage = 10;
    public static readonly TimeSpan PendingLifetime = TimeSpan.FromHours(1);

    public static readonly ApiFailure NotFound = new(404, "attachment_not_found", "Attachment not found");
    public static readonly ApiFailure NotAVideo = new(422, "not_a_video", "Only videos have thumbnails");
    public static readonly ApiFailure TooLarge = new(413, "attachment_too_large", "The file exceeds the upload limit");
    public static readonly ApiFailure Empty = new(400, "empty_attachment", "The file is empty");
    public static readonly ApiFailure TooManyPending = new(409, "too_many_pending_attachments", "Send or wait out your pending uploads first");
    public static readonly ApiFailure RateLimited = new(429, "upload_rate_limited", "You are uploading too quickly", RetryAfter: 60);
    public static readonly ApiFailure Invalid = new(400, "invalid_attachments", "Attachments must be your own unsent uploads");

    /// <summary>Stores an upload as pending. Its type and dimensions come from its bytes; the filename is cleaned.</summary>
    public async Task<Outcome<AttachmentResponse>> UploadAsync(
        Guid memberId, string? filename, Stream body, CancellationToken cancellationToken)
    {
        if (await administration.LoadActorAsync(memberId, cancellationToken) is null)
        {
            return Outcome<AttachmentResponse>.Fail(GuildSessionService.InvalidSession);
        }

        using var gate = await gates.EnterAsync(memberId, cancellationToken);

        var now = DateTimeOffset.UtcNow;
        var mine = db.Attachments.Where(item => item.UploaderMemberId == memberId);

        if (await mine.CountAsync(item => item.CreatedAt > now.AddMinutes(-1), cancellationToken) >= MaxUploadsPerMinute)
        {
            return Outcome<AttachmentResponse>.Fail(RateLimited);
        }

        if (await Pending(mine, now).CountAsync(cancellationToken) >= MaxPending)
        {
            return Outcome<AttachmentResponse>.Fail(TooManyPending);
        }

        string temporary;
        long size;
        string hash;

        try
        {
            (temporary, size, hash) = await storage.ReceiveAsync(body, config.Attachments.MaxUploadBytes, cancellationToken);
        }
        catch (AttachmentTooLargeException)
        {
            return Outcome<AttachmentResponse>.Fail(TooLarge);
        }

        var attachment = new Attachment { UploaderMemberId = memberId, CreatedAt = now, Size = size, Hash = hash };
        bool created = false;

        try
        {
            if (size == 0)
            {
                return Outcome<AttachmentResponse>.Fail(Empty);
            }

            var inspected = await AttachmentInspector.InspectAsync(temporary, cancellationToken);
            attachment.Filename = AttachmentInspector.CleanFilename(filename);
            attachment.ContentType = inspected.ContentType;
            attachment.Width = inspected.Width;
            attachment.Height = inspected.Height;

            using var files = await storage.LockAsync(cancellationToken);

            try
            {
                created = storage.Publish(temporary, hash);
                temporary = "";

                db.Attachments.Add(attachment);
                await db.SaveChangesAsync(cancellationToken);
            }
            catch
            {
                if (created)
                {
                    storage.Delete(hash);
                }

                throw;
            }
        }
        finally
        {
            if (temporary.Length > 0)
            {
                storage.Discard(temporary);
            }
        }

        return Outcome<AttachmentResponse>.Success(Describe(attachment));
    }

    /// <summary>Gives the member's own unsent video its thumbnail. Null on success; one it already has stays.</summary>
    public async Task<ApiFailure?> SetThumbnailAsync(Guid memberId, Guid id, Stream body, CancellationToken cancellationToken)
    {
        if (await administration.LoadActorAsync(memberId, cancellationToken) is null)
        {
            return GuildSessionService.InvalidSession;
        }

        using var gate = await gates.EnterAsync(memberId, cancellationToken);

        var pending = Pending(db.Attachments.Where(item => item.Id == id && item.UploaderMemberId == memberId), DateTimeOffset.UtcNow);

        if (await pending.AsNoTracking().SingleOrDefaultAsync(cancellationToken) is not { } attachment)
        {
            return NotFound;
        }

        if (!attachment.ContentType.StartsWith("video/", StringComparison.Ordinal))
        {
            return NotAVideo;
        }

        if (attachment.ThumbnailHash is not null)
        {
            return null;
        }

        var made = await thumbnails.ProcessAsync(body, cancellationToken);

        if (made.Failure is { } failure)
        {
            return failure;
        }

        using var content = new MemoryStream(made.Value!);
        var (temporary, _, hash) = await storage.ReceiveAsync(content, content.Length, cancellationToken);
        using var files = await storage.LockAsync(cancellationToken);
        bool created = storage.Publish(temporary, hash);
        int updated = 0;

        try
        {
            updated = await pending.ExecuteUpdateAsync(setters => setters.SetProperty(item => item.ThumbnailHash, hash), cancellationToken);
        }
        finally
        {
            if (updated == 0 && created)
            {
                storage.Delete(hash);
            }
        }

        return updated == 0 ? NotFound : null;
    }

    /// <summary>
    /// Opens an attachment for an active member. Sent attachments are readable by every member while their
    /// message and channel exist; pending ones only by their uploader. Deleted, expired and unknown
    /// attachments all return null.
    /// </summary>
    public async Task<AttachmentFile?> OpenAsync(Guid memberId, Guid id, CancellationToken cancellationToken)
    {
        if (await FindAsync(memberId, id, cancellationToken) is not { } attachment ||
            storage.Open(AttachmentStorage.NameOf(attachment.Id, attachment.Hash)) is not { } content)
        {
            return null;
        }

        return new AttachmentFile(attachment, content);
    }

    /// <summary>Opens a video's thumbnail for whoever can open the video; null when it has none.</summary>
    public async Task<Stream?> OpenThumbnailAsync(Guid memberId, Guid id, CancellationToken cancellationToken) =>
        await FindAsync(memberId, id, cancellationToken) is { ThumbnailHash: { } hash } ? storage.Open(hash) : null;

    private Task<Attachment?> FindAsync(Guid memberId, Guid id, CancellationToken cancellationToken)
    {
        var now = DateTimeOffset.UtcNow;

        return db.Attachments.SingleOrDefaultAsync(item => item.Id == id && item.DeletedAt == null &&
            (item.MessageId != null
                ? db.Channels.Any(channel => channel.Id == item.ChannelId && channel.DeletedAt == null)
                : item.UploaderMemberId == memberId && item.CreatedAt > now - PendingLifetime),
            cancellationToken);
    }

    /// <summary>
    /// Inside a message write: attaches the sender's own unsent uploads to the message. Each upload can be
    /// attached once. Returns null if any ID is not an attachable upload of this member.
    /// </summary>
    public async Task<List<Attachment>?> AttachAsync(
        Guid memberId, Guid messageId, Guid channelId, IReadOnlyList<Guid> ids, DateTimeOffset now, CancellationToken cancellationToken)
    {
        if (ids.Count == 0)
        {
            return [];
        }

        int attached = await Pending(db.Attachments.Where(item => item.UploaderMemberId == memberId && ids.Contains(item.Id)), now)
            .ExecuteUpdateAsync(setters => setters
                .SetProperty(item => item.MessageId, messageId)
                .SetProperty(item => item.ChannelId, channelId), cancellationToken);

        if (attached != ids.Count)
        {
            return null;
        }

        var uploads = await db.Attachments.Where(item => ids.Contains(item.Id)).ToListAsync(cancellationToken);

        // Keep the order the sender chose.
        return ids.Select(id => uploads.Single(item => item.Id == id)).ToList();
    }

    /// <summary>The live attachments of these messages, in upload order.</summary>
    public async Task<ILookup<Guid, AttachmentResponse>> ForMessagesAsync(IReadOnlyList<Guid> messageIds, CancellationToken cancellationToken)
    {
        var attachments = await db.Attachments
            .Where(item => item.MessageId != null && messageIds.Contains(item.MessageId.Value) && item.DeletedAt == null)
            .OrderBy(item => item.CreatedAt).ThenBy(item => item.Id)
            .ToListAsync(cancellationToken);

        return attachments.ToLookup(item => item.MessageId!.Value, Describe);
    }

    /// <summary>Removes attachments for good, with the stored files that no other attachment uses.</summary>
    public async Task RemoveAsync(IReadOnlyList<Guid> ids, CancellationToken cancellationToken)
    {
        if (ids.Count == 0)
        {
            return;
        }

        using var files = await storage.LockAsync(cancellationToken);

        var removed = await db.Attachments.Where(item => ids.Contains(item.Id))
            .Select(item => new { item.Id, item.Hash, item.ThumbnailHash })
            .ToListAsync(cancellationToken);

        var names = removed.Select(item => AttachmentStorage.NameOf(item.Id, item.Hash))
            .Concat(removed.Select(item => item.ThumbnailHash).OfType<string>())
            .ToHashSet();

        var others = db.Attachments.Where(item => !ids.Contains(item.Id));
        names.ExceptWith(await others.Where(item => item.Hash != null && names.Contains(item.Hash))
            .Select(item => item.Hash!).Distinct().ToListAsync(cancellationToken));
        names.ExceptWith(await others.Where(item => item.ThumbnailHash != null && names.Contains(item.ThumbnailHash))
            .Select(item => item.ThumbnailHash!).Distinct().ToListAsync(cancellationToken));

        foreach (var name in names)
        {
            storage.Delete(name);
        }

        await db.Attachments.Where(item => ids.Contains(item.Id)).ExecuteDeleteAsync(cancellationToken);
    }

    public AttachmentResponse Describe(Attachment attachment) => new(
        attachment.Id, attachment.Filename, attachment.Size, $"{config.Origin}/attachments/{attachment.Id}",
        attachment.Width, attachment.Height, attachment.ContentType, attachment.Hash, attachment.ThumbnailHash);

    private static IQueryable<Attachment> Pending(IQueryable<Attachment> attachments, DateTimeOffset now) =>
        attachments.Where(item => item.MessageId == null && item.DeletedAt == null && item.CreatedAt > now - PendingLifetime);
}
