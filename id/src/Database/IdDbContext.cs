// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Id.Database.Models;
using Microsoft.EntityFrameworkCore;

namespace Binguschat.Id.Database;

public class IdDbContext(DbContextOptions options) : DbContext(options)
{
    public DbSet<User> Users => Set<User>();
    public DbSet<IdSession> IdSessions => Set<IdSession>();
    public DbSet<Invite> Invites => Set<Invite>();
    public DbSet<ReservedUsername> ReservedUsernames => Set<ReservedUsername>();
    public DbSet<EmailVerification> EmailVerifications => Set<EmailVerification>();

    public DbSet<EmailSendLimit> EmailSendLimits => Set<EmailSendLimit>();

    public DbSet<AccountToken> AccountTokens => Set<AccountToken>();

    public DbSet<EmailChange> EmailChanges => Set<EmailChange>();

    public DbSet<BlobCleanup> BlobCleanup => Set<BlobCleanup>();

    public DbSet<DataExport> DataExports => Set<DataExport>();

    public DbSet<BlobScanProgress> BlobScanProgress => Set<BlobScanProgress>();

    protected override void OnModelCreating(ModelBuilder model)
    {
        var exports = model.Entity<DataExport>();
        exports.HasIndex(item => new { item.Status, item.NextAttemptAt });
        exports.HasIndex(item => item.ExpiresAt);
        exports.HasIndex(item => item.UserId);
        exports.HasOne<User>().WithMany().HasForeignKey(item => item.UserId).OnDelete(DeleteBehavior.Cascade);

        model.Entity<BlobCleanup>().HasKey(item => item.Reference);
        model.Entity<BlobCleanup>().HasIndex(item => item.DueAt);

        var changes = model.Entity<EmailChange>();
        changes.HasKey(change => change.UserId);
        changes.HasIndex(change => change.ExpiresAt);
        changes.HasIndex(change => change.Email).IsUnique();
        changes.HasIndex(change => change.SecretHash).IsUnique();
        changes.HasOne<User>().WithMany().HasForeignKey(change => change.UserId).OnDelete(DeleteBehavior.Cascade);

        var sendLimits = model.Entity<EmailSendLimit>();
        sendLimits.HasKey(limit => new { limit.UserId, limit.Purpose });
        sendLimits.Property(limit => limit.Purpose).HasMaxLength(32);
        sendLimits.HasIndex(limit => limit.WindowStartedAt);
        sendLimits.HasOne<User>().WithMany().HasForeignKey(limit => limit.UserId).OnDelete(DeleteBehavior.Cascade);

        var tokens = model.Entity<AccountToken>();
        tokens.HasKey(token => token.UserId);
        tokens.HasIndex(token => token.ExpiresAt);
        tokens.HasIndex(token => token.SecretHash).IsUnique();
        tokens.HasOne<User>().WithMany().HasForeignKey(token => token.UserId).OnDelete(DeleteBehavior.Cascade);

        var users = model.Entity<User>();

        users.HasIndex(user => new { user.State, user.ActivationPending, user.UpdatedAt });
        users.HasIndex(user => user.Username).IsUnique();
        users.HasIndex(user => user.Email).IsUnique();
        users.Property(user => user.Username).HasMaxLength(32);
        users.Property(user => user.DisplayName).HasMaxLength(64);
        users.Property(user => user.Bio).HasMaxLength(300);
        users.Property(user => user.Version).IsConcurrencyToken();

        var sessions = model.Entity<IdSession>();

        sessions.HasIndex(session => session.SecretHash).IsUnique();
        sessions.HasIndex(session => session.ExpiresAt);
        sessions.HasOne<User>()
            .WithMany()
            .HasForeignKey(session => session.UserId)
            .OnDelete(DeleteBehavior.Cascade);

        model.Entity<Invite>()
            .HasIndex(invite => invite.SecretHash)
            .IsUnique();

        model.Entity<Invite>().HasIndex(invite => invite.ExpiresAt);

        var reservations = model.Entity<ReservedUsername>();

        reservations.HasKey(reservation => reservation.Username);
        reservations.HasIndex(reservation => reservation.ReservedAt);
        reservations.Property(reservation => reservation.Username).HasMaxLength(32);

        var verifications = model.Entity<EmailVerification>();

        verifications.HasKey(verification => verification.UserId);
        verifications.HasIndex(verification => verification.ExpiresAt);
        verifications.HasIndex(verification => verification.Id).IsUnique();
        verifications.HasOne<User>()
            .WithOne()
            .HasForeignKey<EmailVerification>(verification => verification.UserId)
            .OnDelete(DeleteBehavior.Cascade);
    }
}
