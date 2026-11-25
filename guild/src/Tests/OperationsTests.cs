// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Net;
using System.Net.Http.Json;
using System.Text.Json;
using Binguschat.Guild.Administration;
using Binguschat.Guild.Database.Models;
using Binguschat.Guild.Models.Requests;
using Binguschat.Guild.Models.Responses;
using Binguschat.Guild.Services.Attachments;
using Binguschat.Guild.Services.Core;
using Binguschat.Guild.Services.Domain;
using Binguschat.Guild.Services.Events;
using Microsoft.EntityFrameworkCore;
using Xunit;

namespace Binguschat.Guild.Tests;

public sealed class OperationsTests
{
    private static TestApplication App => TestProgram.App;

    [Fact]
    public async Task Retention_removes_only_data_that_can_no_longer_be_used()
    {
        var live = await App.JoinAsync();
        var revoked = await App.JoinAsync();
        var now = DateTimeOffset.UtcNow;

        var revokedSession = (await App.Client(revoked.Token).GetFromJsonAsync<List<SessionSummaryResponse>>("/api/v1/auth/sessions",
            TestApplication.JsonOptions))!.Single().SessionId;
        await App.Client(revoked.Token).DeleteAsync($"/api/v1/auth/sessions/{revokedSession}");

        var expiredChallenge = Guid.NewGuid();
        var usedInvite = Guid.NewGuid();
        var openInvite = Guid.NewGuid();
        var oldAudit = Guid.NewGuid();
        var newAudit = Guid.NewGuid();

        await App.WithDbAsync(async db =>
        {
            db.AdmissionChallenges.Add(new AdmissionChallenge { Id = expiredChallenge, SecretHash = Secrets.Hash(Secrets.Generate()), ExpiresAt = now.AddMinutes(-1) });
            db.Invites.Add(new Invite { Id = usedInvite, SecretHash = Secrets.Hash(Secrets.Generate()), RemainingUses = 0, ExpiresAt = now.AddDays(1) });
            db.Invites.Add(new Invite { Id = openInvite, SecretHash = Secrets.Hash(Secrets.Generate()), RemainingUses = 1, ExpiresAt = now.AddDays(1) });
            db.AuditEntries.Add(new AuditEntry { Id = oldAudit, Action = "test.old", CreatedAt = now.AddDays(-App.Config.Retention.AuditDays - 1) });
            db.AuditEntries.Add(new AuditEntry { Id = newAudit, Action = "test.new", CreatedAt = now });
            await db.SaveChangesAsync();
        });

        await App.Application.Services.GetRequiredService<RetentionWorker>().RunOnceAsync(CancellationToken.None);

        await App.WithDbAsync(async db =>
        {
            Assert.False(await db.GuildSessions.AnyAsync(session => session.Id == revokedSession));
            Assert.True(await db.GuildSessions.AnyAsync(session => session.MemberId == live.Id));
            Assert.False(await db.AdmissionChallenges.AnyAsync(challenge => challenge.Id == expiredChallenge));
            Assert.False(await db.Invites.AnyAsync(invite => invite.Id == usedInvite));
            Assert.True(await db.Invites.AnyAsync(invite => invite.Id == openInvite));
            Assert.False(await db.AuditEntries.AnyAsync(entry => entry.Id == oldAudit));
            Assert.True(await db.AuditEntries.AnyAsync(entry => entry.Id == newAudit));
        });

        // The live session still works afterwards.
        using var still = await App.Client(live.Token).GetAsync("/api/v1/members/me");
        await TestApplication.ExpectAsync(still, HttpStatusCode.OK);
    }

    [Fact]
    public async Task Purging_a_deleted_channel_removes_its_messages_and_files_only_when_requested()
    {
        var channel = await App.ChannelAsync("to-purge");
        var member = await App.JoinAsync();

        using var uploaded = await App.UploadAsync(member.Token, TestApplication.Png(3, 3), "purged.png");
        var upload = (await uploaded.Content.ReadFromJsonAsync<AttachmentResponse>(TestApplication.JsonOptions))!;

        using (var sent = await App.SendAsync(member.Token, channel, "goodbye", attachments: [upload.Id]))
        {
            await TestApplication.ExpectAsync(sent, HttpStatusCode.Created);
        }

        var worker = App.Application.Services.GetRequiredService<RetentionWorker>();
        var storage = App.Application.Services.GetRequiredService<AttachmentStorage>();

        await WithControlAsync(async control =>
        {
            // A live channel cannot be purged.
            Assert.Equal("deleted_channel_not_found", (await control.RequestPurgeAsync(channel, CancellationToken.None))?.Code);
        });

        using (var deleted = await App.Client(await App.OwnerTokenAsync()).DeleteAsync($"/api/v1/channels/{channel}"))
        {
            await TestApplication.ExpectAsync(deleted, HttpStatusCode.NoContent);
        }

        // Deleting alone keeps the content; only an explicit purge removes it.
        await worker.RunOnceAsync(CancellationToken.None);
        Assert.True(await App.WithDbAsync(db => db.Messages.AnyAsync(message => message.ChannelId == channel)));

        await WithControlAsync(async control =>
        {
            Assert.Contains(await control.DeletedChannelsAsync(CancellationToken.None), item => item.Id == channel && item.Messages == 1);
            Assert.Null(await control.RequestPurgeAsync(channel, CancellationToken.None));
        });

        await worker.RunOnceAsync(CancellationToken.None);

        await App.WithDbAsync(async db =>
        {
            Assert.False(await db.Messages.AnyAsync(message => message.ChannelId == channel));
            Assert.False(await db.Attachments.AnyAsync(item => item.Id == upload.Id));
            Assert.False(await db.Channels.AnyAsync(item => item.Id == channel));
            Assert.True(await db.AuditEntries.AnyAsync(entry => entry.Action == "ctl.channel.purge" && entry.TargetChannelId == channel));
        });

        Assert.Null(storage.Open(upload.Id));
    }

    [Fact]
    public async Task Operators_can_revoke_one_member_or_everyone_and_sockets_close_at_once()
    {
        var target = await App.JoinAsync();
        var bystander = await App.JoinAsync();
        var targetEvents = await EventClient.ConnectAsync(App, target.Token);

        await WithControlAsync(async control =>
        {
            var result = await control.RevokeSessionsAsync(target.Id, CancellationToken.None);
            Assert.Equal(1, result.Value!.Revoked);

            var unknown = await control.RevokeSessionsAsync(Guid.NewGuid(), CancellationToken.None);
            Assert.Equal("member_not_found", unknown.Failure?.Code);
        });

        Assert.Equal(EventCloseCodes.InvalidSession, await targetEvents.ClosedAsync());
        await targetEvents.DisposeAsync();

        using (var targetAfter = await App.Client(target.Token).GetAsync("/api/v1/members/me"))
        {
            await TestApplication.ExpectAsync(targetAfter, HttpStatusCode.Unauthorized, "invalid_session");
        }

        using (var bystanderAfter = await App.Client(bystander.Token).GetAsync("/api/v1/members/me"))
        {
            await TestApplication.ExpectAsync(bystanderAfter, HttpStatusCode.OK);
        }

        await WithControlAsync(async control =>
        {
            Assert.True((await control.RevokeSessionsAsync(null, CancellationToken.None)).Value!.Revoked >= 1);
        });

        using var everyone = await App.Client(bystander.Token).GetAsync("/api/v1/members/me");
        await TestApplication.ExpectAsync(everyone, HttpStatusCode.Unauthorized, "invalid_session");

        // Everyone signs in again, including the owner used by other tests.
        App.ResetOwnerSession();
    }

    [Fact]
    public async Task Diagnostics_and_issuer_policy_describe_the_running_guild()
    {
        var member = await App.JoinAsync();

        await WithControlAsync(async control =>
        {
            var diagnostics = await control.DiagnosticsAsync(CancellationToken.None);
            Assert.True(diagnostics.ActiveMembers >= 1 && diagnostics.LiveSessions >= 1);
            Assert.True(diagnostics.EventHead >= diagnostics.DeliveredCursor);

            var issuers = await control.IssuersAsync(CancellationToken.None);
            Assert.Equal("open", issuers.Mode);
            Assert.Contains(issuers.Members, item => item.Issuer == member.Issuer.Origin && item.Trusted && item.ActiveMembers == 1);
        });
    }

    [Fact]
    public async Task Operators_create_list_and_revoke_invites_without_being_members()
    {
        CreatedInviteResponse created = null!;
        CreatedInviteResponse revoked = null!;

        await WithInvitesAsync(async invites =>
        {
            created = (await invites.CreateAsOperatorAsync(new CreateInviteRequest(2, 3600), CancellationToken.None)).Value!;
            revoked = (await invites.CreateAsOperatorAsync(new CreateInviteRequest(null, null), CancellationToken.None)).Value!;

            Assert.Equal(2, created.RemainingUses);
            Assert.Equal(1, revoked.RemainingUses);
            Assert.True((await invites.RevokeAsOperatorAsync(revoked.Id, CancellationToken.None)).Value);

            var again = await invites.RevokeAsOperatorAsync(revoked.Id, CancellationToken.None);
            Assert.Equal("invite_not_found", again.Failure?.Code);
        });

        await JoinWithAsync(created.Invite, HttpStatusCode.Created);
        await JoinWithAsync(created.Invite, HttpStatusCode.Created);
        await JoinWithAsync(created.Invite, HttpStatusCode.BadRequest, "invalid_invite");
        await JoinWithAsync(revoked.Invite, HttpStatusCode.BadRequest, "invalid_invite");

        await WithInvitesAsync(async invites =>
        {
            // The operator's list keeps used-up and revoked invites, unlike members' list.
            var listed = new List<OperatorInviteResponse>();
            Guid? after = null;

            while (await invites.ListForOperatorAsync(after, CancellationToken.None) is { Count: > 0 } page)
            {
                Assert.True(page.Count <= InviteService.OperatorPageSize);
                listed.AddRange(page);
                after = page[^1].Id;
            }

            var used = Assert.Single(listed, invite => invite.Id == created.Id);
            Assert.Equal((null, 0, null), (used.CreatedByMemberId, used.RemainingUses, used.RevokedAt));
            Assert.NotNull(Assert.Single(listed, invite => invite.Id == revoked.Id).RevokedAt);
        });

        await App.WithDbAsync(async db =>
        {
            Assert.Equal(2, await db.AuditEntries.CountAsync(entry => entry.Action == "ctl.invite.create" && entry.ActorMemberId == null
                && entry.CreatedAt >= DateTimeOffset.UtcNow.AddMinutes(-5)));
            Assert.True(await db.AuditEntries.AnyAsync(entry => entry.Action == "ctl.invite.revoke"));
        });
    }

    [Fact]
    public async Task Operators_choose_who_may_join_and_discovery_follows()
    {
        // Opening the guild to everyone would disturb the shared guild, so this test uses its own.
        await using var app = await TestApplication.StartAsync();
        var issuer = app.Issuers.Create();

        async Task<HttpStatusCode> JoinWithoutInviteAsync()
        {
            using var response = await app.CreateSessionAsync(issuer.Proof(Guid.NewGuid(), await app.ChallengeAsync()));
            return response.StatusCode;
        }

        async Task SetAsync(string mode)
        {
            await using var scope = app.Application.Services.CreateAsyncScope();
            var control = ActivatorUtilities.CreateInstance<ControlService>(scope.ServiceProvider);
            Assert.Null(await control.SetMembershipAsync(mode, CancellationToken.None));
        }

        async Task<string?> DiscoveredAsync()
        {
            using var response = await app.Client().GetAsync("/.well-known/binguschat-guild");
            using var document = JsonDocument.Parse(await response.Content.ReadAsStringAsync());
            return document.RootElement.GetProperty("membership").GetString();
        }

        Assert.Equal(HttpStatusCode.Forbidden, await JoinWithoutInviteAsync());

        await SetAsync("open");
        await SetAsync("open");

        Assert.Equal("open", await DiscoveredAsync());
        Assert.Equal(HttpStatusCode.Created, await JoinWithoutInviteAsync());

        await app.WithDbAsync(async db =>
        {
            Assert.Equal(1, await db.AuditEntries.CountAsync(entry => entry.Action == "ctl.membership.set"));
            Assert.Equal(1, await db.GuildEvents.CountAsync(item => item.Type == "guild.updated"));
        });

        await SetAsync("closed");

        Assert.Equal("closed", await DiscoveredAsync());
        Assert.Equal(HttpStatusCode.Forbidden, await JoinWithoutInviteAsync());
    }

    [Fact]
    public async Task Operators_create_channels_that_members_see()
    {
        // A new channel would show up in the shared guild's channel lists, so this test uses its own.
        await using var app = await TestApplication.StartAsync();
        var member = await app.JoinAsync();

        OperatorChannelResponse created;
        await using (var scope = app.Application.Services.CreateAsyncScope())
        {
            var result = await scope.ServiceProvider.GetRequiredService<ChannelService>()
                .CreateAsOperatorAsync(new CreateChannelRequest("random", "Anything goes", 5), CancellationToken.None);

            Assert.Null(result.Failure);
            created = result.Value!;
        }

        Assert.Equal("random", created.Name);
        Assert.Equal("Anything goes", created.Topic);
        Assert.Equal(5, created.SlowmodeSeconds);

        var channels = await app.Client(member.Token).GetFromJsonAsync<List<ChannelResponse>>("/api/v1/channels", TestApplication.JsonOptions);
        Assert.Contains(channels!, channel => channel.Id == created.Id && channel.Position == created.Position);

        await app.WithDbAsync(async db =>
        {
            Assert.True(await db.AuditEntries.AnyAsync(entry =>
                entry.Action == "ctl.channel.create" && entry.ActorMemberId == null && entry.TargetChannelId == created.Id));
            Assert.True(await db.GuildEvents.AnyAsync(item => item.Type == "channel.created" && item.ChannelId == created.Id));
        });
    }

    private static async Task WithControlAsync(Func<ControlService, Task> action)
    {
        await using var scope = App.Application.Services.CreateAsyncScope();
        await action(ActivatorUtilities.CreateInstance<ControlService>(scope.ServiceProvider));
    }

    private static async Task WithInvitesAsync(Func<InviteService, Task> action)
    {
        await using var scope = App.Application.Services.CreateAsyncScope();
        await action(scope.ServiceProvider.GetRequiredService<InviteService>());
    }

    private static async Task JoinWithAsync(string invite, HttpStatusCode status, string? code = null)
    {
        var issuer = App.Issuers.Create();
        using var response = await App.CreateSessionAsync(issuer.Proof(Guid.NewGuid(), await App.ChallengeAsync()), invite);
        await TestApplication.ExpectAsync(response, status, code);
    }
}
