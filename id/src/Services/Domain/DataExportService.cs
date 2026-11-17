// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Data;
using System.Text.Json;
using Binguschat.Id.Configuration;
using Binguschat.Id.Database;
using Binguschat.Id.Database.Models;
using Binguschat.Id.Models;
using Binguschat.Id.Models.Responses;
using Binguschat.Id.Services.Core;
using Microsoft.EntityFrameworkCore;

namespace Binguschat.Id.Services.Domain;

public sealed class DataExportService(
    IdDbContext db, AppConfig config, PasswordHasher passwords, SessionService sessions, IBlobStorage blobs)
{
    private const int MaxAttempts = 3;
    private const int MaxConcurrentJobs = 2;
    private const int MaxPendingJobs = 100;
    private const int MaxSessions = 10000;
    private const int MaxContentBytes = 8 * 1024 * 1024;

    private static readonly JsonSerializerOptions JsonOptions = new()
    {
        PropertyNamingPolicy = JsonNamingPolicy.SnakeCaseLower,
        WriteIndented = true
    };

    public async Task<Outcome<DataExportResponse>> CreateAsync(
        Guid userId, Guid sessionId, string password, CancellationToken cancellationToken)
    {
        var candidate = await db.Users.SingleOrDefaultAsync(user => user.Id == userId, cancellationToken);
        var valid = await passwords.VerifyAsync(password, candidate?.PasswordHash);
        if (valid is null)
        {
            return Outcome<DataExportResponse>.Fail(ServiceError.Busy);
        }

        if (valid != true || candidate is null)
        {
            return Outcome<DataExportResponse>.Fail(ServiceError.InvalidCredentials);
        }

        return await sessions.WithSessionAsync(userId, sessionId, async (user, now) =>
        {
            if (user.PasswordHash != candidate.PasswordHash || user.SecurityGeneration != candidate.SecurityGeneration)
            {
                return Outcome<DataExportResponse>.Fail(ServiceError.InvalidCredentials);
            }

            var existing = await db.DataExports.Where(item => item.UserId == userId && item.ExpiresAt > now &&
                (item.Status == "queued" || item.Status == "processing" || item.Status == "ready"))
                .OrderByDescending(item => item.CreatedAt)
                .Select(item => new DataExportResponse(item.Id, item.Status, item.CreatedAt, item.CompletedAt, item.ExpiresAt))
                .FirstOrDefaultAsync(cancellationToken);

            if (existing is not null)
            {
                return Outcome<DataExportResponse>.Success(existing);
            }

            int pending = await db.DataExports.CountAsync(item => item.ExpiresAt > now &&
                (item.Status == "queued" || item.Status == "processing"), cancellationToken);

            if (pending >= MaxPendingJobs)
            {
                return Outcome<DataExportResponse>.Fail(ServiceError.Busy);
            }

            var job = new DataExport { UserId = userId, CreatedAt = now, NextAttemptAt = now, ExpiresAt = now.AddHours(24) };
            db.DataExports.Add(job);
            await db.SaveChangesAsync(cancellationToken);

            return Outcome<DataExportResponse>.Success(Describe(job));
        }, cancellationToken, IsolationLevel.Serializable);
    }

    public Task<Outcome<DataExportResult>> GetAsync(
        Guid userId, Guid sessionId, Guid id, bool download, CancellationToken cancellationToken) =>
        sessions.WithSessionAsync(userId, sessionId, async (_, now) =>
        {
            var job = await db.DataExports.Where(item => item.Id == id && item.UserId == userId)
                .Select(item => new DataExport
                {
                    Id = item.Id,
                    Status = item.Status,
                    CreatedAt = item.CreatedAt,
                    CompletedAt = item.CompletedAt,
                    ExpiresAt = item.ExpiresAt,
                    Content = download ? item.Content : null
                }).SingleOrDefaultAsync(cancellationToken);

            if (job is null)
            {
                return Outcome<DataExportResult>.Fail(ServiceError.ExportNotFound);
            }

            if (job.ExpiresAt <= now)
            {
                job.Status = "expired";
                job.Content = null;
            }

            return Outcome<DataExportResult>.Success(new DataExportResult(Describe(job), job.Content));
        }, cancellationToken);

    public async Task<DataExport?> ClaimAsync(CancellationToken cancellationToken)
    {
        try
        {
            await using var transaction = await db.Database.BeginTransactionAsync(IsolationLevel.Serializable, cancellationToken);

            var now = DateTimeOffset.UtcNow;
            int running = await db.DataExports.CountAsync(item => item.Status == "processing" && item.LeaseExpiresAt > now, cancellationToken);
            if (running >= MaxConcurrentJobs)
            {
                return null;
            }

            var eligible = db.DataExports.Where(item => item.ExpiresAt > now && item.Attempts < MaxAttempts &&
                ((item.Status == "queued" && item.NextAttemptAt <= now) ||
                 (item.Status == "processing" && item.LeaseExpiresAt <= now)));
            var job = await eligible.OrderBy(item => item.CreatedAt).ThenBy(item => item.Id).FirstOrDefaultAsync(cancellationToken);
            if (job is null)
            {
                return null;
            }

            var lease = Guid.NewGuid();
            int claimed = await eligible.Where(item => item.Id == job.Id).ExecuteUpdateAsync(setters => setters
                .SetProperty(item => item.Status, "processing")
                .SetProperty(item => item.LeaseId, lease)
                .SetProperty(item => item.LeaseExpiresAt, now.AddMinutes(2))
                .SetProperty(item => item.Attempts, item => item.Attempts + 1), cancellationToken);
            if (claimed == 0)
            {
                return null;
            }

            await transaction.CommitAsync(cancellationToken);
            job.LeaseId = lease;
            return job;
        }
        catch (Exception error) when (DatabaseFailures.IsConcurrency(error))
        {
            return null;
        }
    }

    public async Task GenerateAsync(DataExport job, CancellationToken cancellationToken)
    {
        await using var transaction = await db.Database.BeginTransactionAsync(cancellationToken);

        // Same order as account deletion: user first, then export job.
        var users = db.Users.Where(user => user.Id == job.UserId && user.State == "active");
        int active = await users.ExecuteUpdateAsync(setters => setters.SetProperty(user => user.Version, Guid.NewGuid()), cancellationToken);

        var now = DateTimeOffset.UtcNow;
        var owned = db.DataExports.Where(item => item.Id == job.Id && item.LeaseId == job.LeaseId &&
            item.Status == "processing" && item.LeaseExpiresAt > now && item.ExpiresAt > now);
        int locked = await owned.ExecuteUpdateAsync(setters => setters.SetProperty(item => item.LeaseExpiresAt, now.AddMinutes(2)), cancellationToken);

        if (active == 0 || locked == 0)
        {
            return;
        }

        var user = await users.SingleAsync(cancellationToken);

        var pendingEmail = await db.EmailChanges.Where(item => item.UserId == user.Id && item.ExpiresAt > now)
            .Select(item => item.Email).SingleOrDefaultAsync(cancellationToken);

        var sessionData = await db.IdSessions.Where(item => item.UserId == user.Id)
            .OrderBy(item => item.CreatedAt).ThenBy(item => item.Id).Take(MaxSessions + 1)
            .Select(item => new SessionResponse(item.Id, item.CreatedAt, item.LastActivityAt, item.ExpiresAt, false))
            .ToListAsync(cancellationToken);

        if (sessionData.Count > MaxSessions)
        {
            throw new InvalidOperationException("Account export exceeds session limit");
        }

        byte[]? avatar = null;
        if (user.AvatarBlob is not null)
        {
            var parts = user.AvatarBlob.Split(':', 3);
            if (parts is not ["fs", var pool, var id])
            {
                throw new InvalidOperationException("Unsupported avatar storage provider");
            }

            await using var input = await blobs.ReadAsync(pool, id, cancellationToken)
                ?? throw new IOException("Avatar blob is missing");

            using var buffer = new MemoryStream();
            var chunk = new byte[8192];
            int count;

            while ((count = await input.ReadAsync(chunk, cancellationToken)) > 0)
            {
                if (buffer.Length + count > AvatarImageProcessor.MaxUploadBytes)
                {
                    throw new InvalidOperationException("Avatar exceeds export size limit");
                }

                buffer.Write(chunk, 0, count);
            }

            avatar = buffer.ToArray();
        }

        var account = new ExportAccountResponse(
            user.Id, config.Issuer, user.Username!, user.DisplayName!, user.Bio,
            user.AvatarBlob is null ? null : $"{config.Issuer}/avatars/{Path.GetFileName(user.AvatarBlob)}",
            user.ProfileVersion, user.Email!, user.EmailVerified, user.ActivationPending,
            pendingEmail, user.CreatedAt, user.UpdatedAt, user.UsernameChangedAt);
        var content = JsonSerializer.SerializeToUtf8Bytes(new AccountDataExportResponse(1, now, account, sessionData, avatar), JsonOptions);
        if (content.Length > MaxContentBytes)
        {
            throw new InvalidOperationException("Account export exceeds size limit");
        }

        var completedAt = DateTimeOffset.UtcNow;

        // The job row remains locked until commit, fencing stale workers and cleanup.
        await db.DataExports.Where(item => item.Id == job.Id && item.LeaseId == job.LeaseId).ExecuteUpdateAsync(setters => setters
            .SetProperty(item => item.Content, content)
            .SetProperty(item => item.Status, "ready")
            .SetProperty(item => item.CompletedAt, completedAt)
            .SetProperty(item => item.ExpiresAt, completedAt.AddHours(24))
            .SetProperty(item => item.LeaseId, (Guid?)null)
            .SetProperty(item => item.LeaseExpiresAt, (DateTimeOffset?)null), cancellationToken);
        await transaction.CommitAsync(cancellationToken);
    }

    public async Task RetryAsync(DataExport job, CancellationToken cancellationToken)
    {
        await db.DataExports.Where(item => item.Id == job.Id && item.LeaseId == job.LeaseId && item.Status == "processing")
            .ExecuteUpdateAsync(setters => setters
                .SetProperty(item => item.Status, item => item.Attempts >= MaxAttempts ? "failed" : "queued")
                .SetProperty(item => item.NextAttemptAt, DateTimeOffset.UtcNow.AddMinutes(1))
                .SetProperty(item => item.LeaseId, (Guid?)null)
                .SetProperty(item => item.LeaseExpiresAt, (DateTimeOffset?)null), cancellationToken);
    }

    public async Task CleanupAsync(CancellationToken cancellationToken)
    {
        var now = DateTimeOffset.UtcNow;

        var expired = db.DataExports.Where(item => item.ExpiresAt <= now ||
            !db.Users.Any(user => user.Id == item.UserId && user.State == "active"));

        var expiredIds = await expired.OrderBy(item => item.ExpiresAt).ThenBy(item => item.Id)
            .Select(item => item.Id).Take(config.Retention.BatchSize).ToListAsync(cancellationToken);
        await expired.Where(item => expiredIds.Contains(item.Id)).ExecuteDeleteAsync(cancellationToken);

        var exhausted = db.DataExports.Where(item => item.Status == "processing" && item.LeaseExpiresAt <= now && item.Attempts >= MaxAttempts);
        var exhaustedIds = await exhausted.OrderBy(item => item.LeaseExpiresAt).ThenBy(item => item.Id)
            .Select(item => item.Id).Take(config.Retention.BatchSize).ToListAsync(cancellationToken);

        await exhausted.Where(item => exhaustedIds.Contains(item.Id))
            .ExecuteUpdateAsync(setters => setters
                .SetProperty(item => item.Status, "failed")
                .SetProperty(item => item.LeaseId, (Guid?)null)
                .SetProperty(item => item.LeaseExpiresAt, (DateTimeOffset?)null), cancellationToken);
    }

    private static DataExportResponse Describe(DataExport item) =>
        new(item.Id, item.Status, item.CreatedAt, item.CompletedAt, item.ExpiresAt);
}
