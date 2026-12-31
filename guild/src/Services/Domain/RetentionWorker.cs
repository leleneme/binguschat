// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Guild.Configuration;
using Binguschat.Guild.Database;
using Binguschat.Guild.Services.Attachments;
using Microsoft.EntityFrameworkCore;

namespace Binguschat.Guild.Services.Domain;

/// <summary>
/// Removes data that can no longer be used: dead sessions, expired challenges, finished invites and old
/// audit entries and old link previews. Also carries out channel purges an operator requested for deleted channels.
/// </summary>
public sealed class RetentionWorker(
    IServiceScopeFactory scopes, AppConfig config, ILogger<RetentionWorker> logger) : BackgroundService
{
    public const int BatchSize = 1000;
    private static readonly TimeSpan Interval = TimeSpan.FromMinutes(5);

    protected override async Task ExecuteAsync(CancellationToken stoppingToken)
    {
        while (!stoppingToken.IsCancellationRequested)
        {
            try
            {
                await RunOnceAsync(stoppingToken);
                await Task.Delay(Interval, stoppingToken);
            }
            catch (OperationCanceledException) when (stoppingToken.IsCancellationRequested)
            {
                return;
            }
            catch (Exception error)
            {
                logger.LogWarning("Retention failed ({Type}); will retry", error.GetType().Name);
                await Task.Delay(Interval, stoppingToken);
            }
        }
    }

    public async Task RunOnceAsync(CancellationToken cancellationToken)
    {
        await using var scope = scopes.CreateAsyncScope();
        var db = scope.ServiceProvider.GetRequiredService<GuildDbContext>();
        var deadlines = scope.ServiceProvider.GetRequiredService<SessionDeadlines>();
        var now = DateTimeOffset.UtcNow;

        // Sessions are dead once revoked, idle-expired, or past the window in which revalidation could still recover them.
        var unrecoverable = now - (SessionDeadlines.Freshness + deadlines.Grace + SessionDeadlines.Recovery);
        await DeleteBatchAsync(db.GuildSessions.Where(session =>
            session.RevokedAt != null || session.IdleExpiresAt <= now || session.IdentityVerifiedAt <= unrecoverable)
            .Select(session => session.Id), ids => db.GuildSessions.Where(session => ids.Contains(session.Id)), cancellationToken);

        await DeleteBatchAsync(db.AdmissionChallenges.Where(challenge => challenge.ExpiresAt <= now).Select(challenge => challenge.Id),
            ids => db.AdmissionChallenges.Where(challenge => ids.Contains(challenge.Id)), cancellationToken);

        await DeleteBatchAsync(db.Invites.Where(invite => invite.RevokedAt != null || invite.ExpiresAt <= now || invite.RemainingUses <= 0)
            .Select(invite => invite.Id), ids => db.Invites.Where(invite => ids.Contains(invite.Id)), cancellationToken);

        var auditCutoff = now.AddDays(-config.Retention.AuditDays);
        await DeleteBatchAsync(db.AuditEntries.Where(entry => entry.CreatedAt < auditCutoff).Select(entry => entry.Id),
            ids => db.AuditEntries.Where(entry => ids.Contains(entry.Id)), cancellationToken);

        // Kept past their time, to fall back on while a site has trouble.
        var previewCutoff = now.AddDays(-1);
        await db.LinkPreviews.Where(preview => preview.ExpiresAt < previewCutoff).ExecuteDeleteAsync(cancellationToken);

        await PurgeChannelsAsync(db, scope.ServiceProvider.GetRequiredService<AttachmentService>(), cancellationToken);
    }

    // Removes a requested channel's content: attachment files and rows, mentions (with their messages), then
    // the channel itself once empty. Only deleted channels can have a purge requested.
    private async Task PurgeChannelsAsync(GuildDbContext db, AttachmentService attachments, CancellationToken cancellationToken)
    {
        var channels = await db.Channels.Where(channel => channel.PurgeRequestedAt != null && channel.DeletedAt != null)
            .Select(channel => channel.Id).ToListAsync(cancellationToken);

        foreach (var channelId in channels)
        {
            var messages = await db.Messages.Where(message => message.ChannelId == channelId)
                .Select(message => message.Id).Take(BatchSize).ToListAsync(cancellationToken);

            var files = await db.Attachments.Where(item => item.MessageId != null && messages.Contains(item.MessageId.Value))
                .Select(item => item.Id).ToListAsync(cancellationToken);

            await attachments.RemoveAsync(files, cancellationToken);
            await db.Messages.Where(message => messages.Contains(message.Id)).ExecuteDeleteAsync(cancellationToken);

            if (messages.Count < BatchSize)
            {
                await db.Channels.Where(channel => channel.Id == channelId).ExecuteDeleteAsync(cancellationToken);
                logger.LogInformation("Purged deleted channel {ChannelId}", channelId);
            }
        }
    }

    private static async Task DeleteBatchAsync<T>(
        IQueryable<Guid> eligible, Func<List<Guid>, IQueryable<T>> rows, CancellationToken cancellationToken)
    {
        var ids = await eligible.Take(BatchSize).ToListAsync(cancellationToken);

        if (ids.Count > 0)
        {
            await rows(ids).ExecuteDeleteAsync(cancellationToken);
        }
    }
}
