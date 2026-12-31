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
    GuildDbContext db, GuildAdministration administration, AttachmentStorage storage, UploadGates gates, AppConfig config)
{
    public const int MaxPending = 10;
    public const int MaxUploadsPerMinute = 10;
    public const int MaxPerMessage = 10;
    public static readonly TimeSpan PendingLifetime = TimeSpan.FromHours(1);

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

    /// <summary>
    /// Opens an attachment for an active member. Sent attachments are readable by every member while their
    /// message and channel exist; pending ones only by their uploader. Deleted, expired and unknown
    /// attachments all return null.
    /// </summary>
    public async Task<AttachmentFile?> OpenAsync(Guid memberId, Guid id, CancellationToken cancellationToken)
    {
        var now = DateTimeOffset.UtcNow;

        var attachment = await db.Attachments.SingleOrDefaultAsync(item => item.Id == id && item.DeletedAt == null &&
            (item.MessageId != null
                ? db.Channels.Any(channel => channel.Id == item.ChannelId && channel.DeletedAt == null)
                : item.UploaderMemberId == memberId && item.CreatedAt > now - PendingLifetime),
            cancellationToken);

        if (attachment is null || storage.Open(AttachmentStorage.NameOf(attachment.Id, attachment.Hash)) is not { } content)
        {
            return null;
        }

        return new AttachmentFile(attachment, content);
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

        var unused = await db.Attachments
            .Where(item => ids.Contains(item.Id) && (item.Hash == null ||
                !db.Attachments.Any(other => other.Hash == item.Hash && !ids.Contains(other.Id))))
            .Select(item => new { item.Id, item.Hash })
            .ToListAsync(cancellationToken);

        foreach (var name in unused.Select(item => AttachmentStorage.NameOf(item.Id, item.Hash)).Distinct())
        {
            storage.Delete(name);
        }

        await db.Attachments.Where(item => ids.Contains(item.Id)).ExecuteDeleteAsync(cancellationToken);
    }

    public AttachmentResponse Describe(Attachment attachment) => new(
        attachment.Id, attachment.Filename, attachment.Size, $"{config.Origin}/attachments/{attachment.Id}",
        attachment.Width, attachment.Height, attachment.ContentType, attachment.Hash);

    private static IQueryable<Attachment> Pending(IQueryable<Attachment> attachments, DateTimeOffset now) =>
        attachments.Where(item => item.MessageId == null && item.DeletedAt == null && item.CreatedAt > now - PendingLifetime);
}
