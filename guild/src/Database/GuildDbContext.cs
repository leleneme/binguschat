// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Guild.Database.Models;
using Binguschat.Guild.Models;
using Microsoft.EntityFrameworkCore;

namespace Binguschat.Guild.Database;

public sealed class GuildDbContext(DbContextOptions<GuildDbContext> options) : DbContext(options)
{
    public DbSet<GuildSettings> GuildSettings => Set<GuildSettings>();
    public DbSet<Member> Members => Set<Member>();
    public DbSet<Role> Roles => Set<Role>();
    public DbSet<GuildEmoji> GuildEmojis => Set<GuildEmoji>();
    public DbSet<MemberRole> MemberRoles => Set<MemberRole>();
    public DbSet<ChannelRoleOverride> ChannelRoleOverrides => Set<ChannelRoleOverride>();
    public DbSet<Attachment> Attachments => Set<Attachment>();
    public DbSet<MessageMention> MessageMentions => Set<MessageMention>();
    public DbSet<MessageReaction> MessageReactions => Set<MessageReaction>();
    public DbSet<MessageReactionCount> MessageReactionCounts => Set<MessageReactionCount>();
    public DbSet<MessagePin> MessagePins => Set<MessagePin>();
    public DbSet<LinkPreview> LinkPreviews => Set<LinkPreview>();
    public DbSet<Channel> Channels => Set<Channel>();
    public DbSet<GuildSession> GuildSessions => Set<GuildSession>();
    public DbSet<AdmissionChallenge> AdmissionChallenges => Set<AdmissionChallenge>();
    public DbSet<Invite> Invites => Set<Invite>();
    public DbSet<Ban> Bans => Set<Ban>();
    public DbSet<Message> Messages => Set<Message>();
    public DbSet<EventHead> EventHeads => Set<EventHead>();
    public DbSet<GuildEvent> GuildEvents => Set<GuildEvent>();
    public DbSet<AuditEntry> AuditEntries => Set<AuditEntry>();

    protected override void OnModelCreating(ModelBuilder model)
    {
        var guild = model.Entity<GuildSettings>();
        guild.ToTable("guild_settings", table => table.HasCheckConstraint("ck_guild_settings_singleton", "id = 1"));
        guild.Property(item => item.Id).ValueGeneratedNever();
        guild.HasIndex(item => item.GuildId).IsUnique();
        guild.Property(item => item.Origin).HasMaxLength(512);
        guild.Property(item => item.Name).HasMaxLength(100);
        guild.Property(item => item.IconHash).HasMaxLength(64);
        guild.Property(item => item.Version).IsConcurrencyToken();
        guild.HasOne<Member>().WithMany().HasForeignKey(item => item.OwnerMemberId).OnDelete(DeleteBehavior.Restrict);

        var members = model.Entity<Member>();
        members.HasIndex(item => new { item.Issuer, item.Subject }).IsUnique();
        members.Property(item => item.Issuer).HasMaxLength(512);
        members.Property(item => item.State).HasMaxLength(16);
        members.Property(item => item.Username).HasMaxLength(32);
        members.Property(item => item.DisplayName).HasMaxLength(64);
        members.Property(item => item.Bio).HasMaxLength(300);
        members.Property(item => item.Avatar).HasMaxLength(2048);
        members.Property(item => item.Version).IsConcurrencyToken();

        guild.Property(item => item.MembershipMode).HasMaxLength(16);

        var roles = model.Entity<Role>();
        roles.Property(item => item.Name).HasMaxLength(100);
        // Positions are unique; reordering renumbers in two phases to avoid transient collisions.
        roles.HasIndex(item => item.Position).IsUnique();

        var emojis = model.Entity<GuildEmoji>();
        emojis.Property(item => item.Name).HasMaxLength(EmojiRules.MaxNameLength);
        emojis.Property(item => item.Hash).HasMaxLength(64);
        emojis.HasIndex(item => item.Name).IsUnique();
        emojis.HasIndex(item => item.Hash);
        emojis.HasOne<Member>().WithMany().HasForeignKey(item => item.CreatedByMemberId).OnDelete(DeleteBehavior.Restrict);

        var memberRoles = model.Entity<MemberRole>();
        memberRoles.HasKey(item => new { item.MemberId, item.RoleId });
        memberRoles.HasIndex(item => item.RoleId);
        memberRoles.HasOne<Member>().WithMany().HasForeignKey(item => item.MemberId).OnDelete(DeleteBehavior.Restrict);
        memberRoles.HasOne<Role>().WithMany().HasForeignKey(item => item.RoleId).OnDelete(DeleteBehavior.Cascade);

        var channels = model.Entity<Channel>();
        channels.Property(item => item.Name).HasMaxLength(100);
        channels.Property(item => item.Topic).HasMaxLength(1000);
        channels.Property(item => item.Type).HasMaxLength(16);
        channels.Property(item => item.Version).IsConcurrencyToken();
        channels.HasIndex(item => new { item.Position, item.Id });

        var overrides = model.Entity<ChannelRoleOverride>();
        overrides.HasKey(item => new { item.ChannelId, item.RoleId });
        overrides.HasIndex(item => item.RoleId);
        overrides.HasOne<Channel>().WithMany().HasForeignKey(item => item.ChannelId).OnDelete(DeleteBehavior.Cascade);
        overrides.HasOne<Role>().WithMany().HasForeignKey(item => item.RoleId).OnDelete(DeleteBehavior.Cascade);

        var sessions = model.Entity<GuildSession>();
        sessions.HasIndex(item => item.SecretHash).IsUnique();
        sessions.HasIndex(item => item.IdleExpiresAt);
        sessions.HasIndex(item => item.IdentityVerifiedAt);
        sessions.HasOne<Member>().WithMany().HasForeignKey(item => item.MemberId).OnDelete(DeleteBehavior.Restrict);

        var challenges = model.Entity<AdmissionChallenge>();
        challenges.HasIndex(item => item.SecretHash).IsUnique();
        challenges.HasIndex(item => item.ExpiresAt);

        var invites = model.Entity<Invite>();
        invites.HasIndex(item => item.SecretHash).IsUnique();
        invites.HasIndex(item => item.ExpiresAt);
        invites.HasOne<Member>().WithMany().HasForeignKey(item => item.CreatedByMemberId).OnDelete(DeleteBehavior.Restrict);

        var bans = model.Entity<Ban>();
        bans.HasKey(item => item.MemberId);
        bans.Property(item => item.Reason).HasMaxLength(1000);
        bans.HasOne<Member>().WithMany().HasForeignKey(item => item.MemberId).OnDelete(DeleteBehavior.Restrict);
        bans.HasOne<Member>().WithMany().HasForeignKey(item => item.CreatedByMemberId).OnDelete(DeleteBehavior.Restrict);

        var messages = model.Entity<Message>();
        messages.Property(item => item.Content).HasMaxLength(4000);
        messages.Property(item => item.Kind).HasMaxLength(MessageKinds.MaxLength).HasDefaultValue(MessageKinds.Default);
        messages.Property(item => item.Data).HasColumnType("jsonb");
        messages.Property(item => item.Embeds).HasColumnType("jsonb");
        messages.HasIndex(item => new { item.AuthorMemberId, item.ChannelId, item.ClientMessageId }).IsUnique();
        messages.HasIndex(item => new { item.ChannelId, item.CreatedSequence }).IsUnique();
        // Per-member send limits and author search look up a member's messages by time.
        messages.HasIndex(item => new { item.AuthorMemberId, item.CreatedAt });
        messages.HasIndex(item => new { item.ChannelId, item.CreatedAt });
        messages.HasGeneratedTsVectorColumn(item => item.SearchVector, "simple", item => new { item.Content })
            .HasIndex(item => item.SearchVector).HasMethod("GIN");

        var mentions = model.Entity<MessageMention>();
        mentions.HasKey(item => new { item.MessageId, item.MemberId });
        mentions.HasIndex(item => new { item.MemberId, item.MessageId });
        mentions.HasOne<Message>().WithMany().HasForeignKey(item => item.MessageId).OnDelete(DeleteBehavior.Cascade);
        mentions.HasOne<Member>().WithMany().HasForeignKey(item => item.MemberId).OnDelete(DeleteBehavior.Restrict);

        var reactions = model.Entity<MessageReaction>();
        reactions.HasKey(item => new { item.MessageId, item.MemberId, item.Emoji });
        reactions.Property(item => item.Emoji).HasMaxLength(MessageReactionRules.MaxStoredEmojiLength);
        reactions.HasOne<Message>().WithMany().HasForeignKey(item => item.MessageId).OnDelete(DeleteBehavior.Cascade);
        reactions.HasOne<Member>().WithMany().HasForeignKey(item => item.MemberId).OnDelete(DeleteBehavior.Restrict);

        var reactionCounts = model.Entity<MessageReactionCount>();
        reactionCounts.HasKey(item => new { item.MessageId, item.Emoji });
        reactionCounts.Property(item => item.Emoji).HasMaxLength(MessageReactionRules.MaxStoredEmojiLength);
        reactionCounts.ToTable(table => table.HasCheckConstraint("ck_message_reaction_counts_positive", "count > 0"));
        reactionCounts.HasOne<Message>().WithMany().HasForeignKey(item => item.MessageId).OnDelete(DeleteBehavior.Cascade);

        var pins = model.Entity<MessagePin>();
        pins.HasKey(item => item.MessageId);
        pins.HasIndex(item => new { item.ChannelId, item.Sequence }).IsUnique();
        pins.HasOne<Message>().WithMany().HasForeignKey(item => item.MessageId).OnDelete(DeleteBehavior.Cascade);
        pins.HasOne<Member>().WithMany().HasForeignKey(item => item.PinnedByMemberId).OnDelete(DeleteBehavior.Restrict);

        var attachments = model.Entity<Attachment>();
        attachments.Property(item => item.Filename).HasMaxLength(255);
        attachments.Property(item => item.ContentType).HasMaxLength(64);
        attachments.Property(item => item.Hash).HasMaxLength(64);
        attachments.Property(item => item.ThumbnailHash).HasMaxLength(64);
        attachments.HasIndex(item => item.MessageId);
        attachments.HasIndex(item => new { item.UploaderMemberId, item.CreatedAt });
        attachments.HasIndex(item => item.DeletedAt);
        attachments.HasIndex(item => item.Hash);
        attachments.HasIndex(item => item.ThumbnailHash);
        attachments.HasOne<Message>().WithMany().HasForeignKey(item => item.MessageId).OnDelete(DeleteBehavior.Restrict);
        attachments.HasOne<Member>().WithMany().HasForeignKey(item => item.UploaderMemberId).OnDelete(DeleteBehavior.Restrict);
        messages.HasOne<Channel>().WithMany().HasForeignKey(item => item.ChannelId).OnDelete(DeleteBehavior.Restrict);
        messages.HasOne<Member>().WithMany().HasForeignKey(item => item.AuthorMemberId).OnDelete(DeleteBehavior.Restrict);
        messages.HasOne<Message>().WithMany().HasForeignKey(item => item.ReplyToId).OnDelete(DeleteBehavior.SetNull);

        var previews = model.Entity<LinkPreview>();
        previews.HasKey(item => item.Key);
        previews.Property(item => item.Key).HasMaxLength(64);
        previews.Property(item => item.Data).HasColumnType("jsonb");
        previews.HasIndex(item => item.ExpiresAt);

        var head = model.Entity<EventHead>();
        head.ToTable("event_heads", table => table.HasCheckConstraint("ck_event_heads_singleton", "id = 1"));
        head.Property(item => item.Id).ValueGeneratedNever();

        var events = model.Entity<GuildEvent>();
        events.HasKey(item => item.Sequence);
        events.Property(item => item.Sequence).ValueGeneratedNever();
        events.Property(item => item.Type).HasMaxLength(64);
        events.HasIndex(item => item.CreatedAt);
        // Event resource IDs intentionally survive deletion of the referenced resource.

        var audit = model.Entity<AuditEntry>();
        audit.Property(item => item.Action).HasMaxLength(64);
        audit.HasIndex(item => item.CreatedAt);
        audit.HasOne<Member>().WithMany().HasForeignKey(item => item.ActorMemberId).OnDelete(DeleteBehavior.Restrict);
        audit.HasOne<Member>().WithMany().HasForeignKey(item => item.TargetMemberId).OnDelete(DeleteBehavior.Restrict);
    }
}
