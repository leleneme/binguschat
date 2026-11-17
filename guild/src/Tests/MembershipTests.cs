// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Net;
using System.Net.Http.Json;
using Binguschat.Guild.Models.Responses;
using Microsoft.EntityFrameworkCore;
using Xunit;

namespace Binguschat.Guild.Tests;

public sealed class MembershipTests
{
    private static TestApplication App => TestProgram.App;

    [Fact]
    public async Task Joining_follows_the_membership_mode_and_spends_invites_only_when_they_admit()
    {
        using var owner = App.Client(await App.OwnerTokenAsync());
        var invite = await App.InviteAsync(uses: 2);

        try
        {
            // invite_only (the default): no invite, or a bad one, is refused.
            var issuer = App.Issuers.Create();

            using (var noInvite = await App.CreateSessionAsync(issuer.Proof(Guid.NewGuid(), await App.ChallengeAsync())))
            {
                await TestApplication.ExpectAsync(noInvite, HttpStatusCode.Forbidden, "membership_required");
            }

            using (var badInvite = await App.CreateSessionAsync(issuer.Proof(Guid.NewGuid(), await App.ChallengeAsync()), Fake()))
            {
                await TestApplication.ExpectAsync(badInvite, HttpStatusCode.BadRequest, "invalid_invite");
            }

            using (var joined = await App.CreateSessionAsync(issuer.Proof(Guid.NewGuid(), await App.ChallengeAsync()), invite))
            {
                await TestApplication.ExpectAsync(joined, HttpStatusCode.Created);
            }

            Assert.Equal(1, await RemainingUsesAsync(owner));

            // closed: nobody new joins, and the invite is left unspent.
            await SetModeAsync(owner, "closed");

            using (var closed = await App.CreateSessionAsync(issuer.Proof(Guid.NewGuid(), await App.ChallengeAsync()), invite))
            {
                await TestApplication.ExpectAsync(closed, HttpStatusCode.Forbidden, "membership_required");
            }

            Assert.Equal(1, await RemainingUsesAsync(owner));

            // open: anyone with a valid proof joins, and the discovery document says so.
            await SetModeAsync(owner, "open");

            using (var open = await App.CreateSessionAsync(issuer.Proof(Guid.NewGuid(), await App.ChallengeAsync())))
            {
                await TestApplication.ExpectAsync(open, HttpStatusCode.Created);
            }

            var discovery = await App.Client().GetFromJsonAsync<DiscoveryResponse>("/.well-known/binguschat-guild", TestApplication.JsonOptions);
            Assert.Equal(("open", 30, 7), (discovery!.Membership, discovery.IdentityFreshnessDays, discovery.IdentityGraceDays));
        }
        finally
        {
            await SetModeAsync(owner, "invite_only");
        }
    }

    [Fact]
    public async Task Used_up_and_revoked_invites_are_refused()
    {
        var invite = await App.InviteAsync(uses: 1);
        await JoinWithAsync(invite, HttpStatusCode.Created);
        await JoinWithAsync(invite, HttpStatusCode.BadRequest, "invalid_invite");

        using var owner = App.Client(await App.OwnerTokenAsync());
        var revoked = await App.InviteAsync(uses: 5);
        var listed = await owner.GetFromJsonAsync<List<InviteResponse>>("/api/v1/invites", TestApplication.JsonOptions);

        using (var revoke = await owner.DeleteAsync($"/api/v1/invites/{listed!.Last().Id}"))
        {
            await TestApplication.ExpectAsync(revoke, HttpStatusCode.NoContent);
        }

        await JoinWithAsync(revoked, HttpStatusCode.BadRequest, "invalid_invite");
    }

    [Fact]
    public async Task Leaving_ends_sessions_and_roles_and_rejoining_keeps_the_security_generation()
    {
        var role = await App.RoleAsync("leaver");
        var member = await App.JoinAsync(generation: 2);
        await App.AssignAsync(member.Id, role);

        using (var client = App.Client(member.Token))
        using (var leave = await client.DeleteAsync("/api/v1/members/me"))
        {
            await TestApplication.ExpectAsync(leave, HttpStatusCode.NoContent);

            using var after = await client.GetAsync("/api/v1/members/me");
            await TestApplication.ExpectAsync(after, HttpStatusCode.Unauthorized, "invalid_session");
        }

        Assert.False(await App.WithDbAsync(db => db.MemberRoles.AnyAsync(item => item.MemberId == member.Id)));

        // An older generation cannot rejoin, and the failed attempt does not spend the invite.
        var invite = await App.InviteAsync(uses: 1);

        using (var stale = await App.CreateSessionAsync(member.Issuer.Proof(member.Subject, await App.ChallengeAsync(), generation: 1), invite))
        {
            await TestApplication.ExpectAsync(stale, HttpStatusCode.Forbidden, "stale_security_generation");
        }

        using var rejoined = await App.CreateSessionAsync(member.Issuer.Proof(member.Subject, await App.ChallengeAsync(), generation: 2), invite);
        await TestApplication.ExpectAsync(rejoined, HttpStatusCode.Created);

        var session = (await rejoined.Content.ReadFromJsonAsync<GuildSessionResponse>(TestApplication.JsonOptions))!;
        Assert.Equal(member.Id, session.MemberId);
    }

    [Fact]
    public async Task Moderation_needs_the_permission_and_a_strictly_higher_rank()
    {
        var high = await App.RoleAsync("high", new { kick_members = true });
        var low = await App.RoleAsync("low", new { kick_members = true });

        var moderator = await App.JoinAsync();
        var peer = await App.JoinAsync();
        var other = await App.JoinAsync();
        var plain = await App.JoinAsync();
        await App.AssignAsync(moderator.Id, high);
        await App.AssignAsync(peer.Id, low);
        await App.AssignAsync(other.Id, low);

        // Same highest role: neither can act on the other.
        await ExpectAsync(peer, client => client.DeleteAsync($"/api/v1/members/{other.Id}"), HttpStatusCode.Forbidden, "insufficient_rank");

        // Lower cannot act on higher; no permission at all is refused first.
        await ExpectAsync(peer, client => client.DeleteAsync($"/api/v1/members/{moderator.Id}"), HttpStatusCode.Forbidden, "insufficient_rank");
        await ExpectAsync(plain, client => client.DeleteAsync($"/api/v1/members/{peer.Id}"), HttpStatusCode.Forbidden, "missing_permission");

        await ExpectAsync(moderator, client => client.DeleteAsync($"/api/v1/members/{peer.Id}"), HttpStatusCode.NoContent);
        await ExpectAsync(peer, client => client.GetAsync("/api/v1/members/me"), HttpStatusCode.Unauthorized, "invalid_session");

        // Nobody, whatever their roles, can kick or ban the owner, and the owner cannot leave.
        var ownerId = (await App.Client(await App.OwnerTokenAsync()).GetFromJsonAsync<SelfResponse>("/api/v1/members/me", TestApplication.JsonOptions))!.Member.Id;
        await ExpectAsync(moderator, client => client.DeleteAsync($"/api/v1/members/{ownerId}"), HttpStatusCode.Forbidden, "insufficient_rank");

        using var owner = App.Client(await App.OwnerTokenAsync());
        using var ownerLeave = await owner.DeleteAsync("/api/v1/members/me");
        await TestApplication.ExpectAsync(ownerLeave, HttpStatusCode.Conflict, "owner_cannot_leave");
    }

    [Fact]
    public async Task Role_managers_only_touch_roles_below_their_own_and_grant_only_what_they_have()
    {
        var top = await App.RoleAsync("role-manager", new { manage_roles = true, ban_members = true });
        var manager = await App.JoinAsync();
        var target = await App.JoinAsync();
        await App.AssignAsync(manager.Id, top);

        // Creating: permissions the manager has are fine, others are refused.
        var created = await SendAsync(manager, client => client.PostAsJsonAsync("/api/v1/roles", new { name = "helper", permissions = new { ban_members = true } }));
        await TestApplication.ExpectAsync(created, HttpStatusCode.OK);
        var helper = (await created.Content.ReadFromJsonAsync<RoleResponse>(TestApplication.JsonOptions))!;

        await ExpectAsync(manager, client => client.PostAsJsonAsync("/api/v1/roles", new { name = "x", permissions = new { manage_guild = true } }),
            HttpStatusCode.Forbidden, "cannot_grant_permission");

        // The manager's own highest role, and positions at or above it, are out of reach.
        await ExpectAsync(manager, client => client.PatchAsJsonAsync($"/api/v1/roles/{top}", new { name = "mine" }),
            HttpStatusCode.Forbidden, "insufficient_rank");

        var topPosition = (await RolesAsync()).Single(role => role.Id == top).Position;
        await ExpectAsync(manager, client => client.PatchAsJsonAsync($"/api/v1/roles/{helper.Id}", new { position = topPosition }),
            HttpStatusCode.Forbidden, "insufficient_rank");

        // Assigning: lower roles yes, their own top role no.
        await ExpectAsync(manager, client => client.PutAsJsonAsync($"/api/v1/members/{target.Id}/roles", new { role_ids = new[] { helper.Id } }),
            HttpStatusCode.OK);
        await ExpectAsync(manager, client => client.PutAsJsonAsync($"/api/v1/members/{target.Id}/roles", new { role_ids = new[] { helper.Id, top } }),
            HttpStatusCode.Forbidden, "insufficient_rank");

        // The everyone role keeps its name and place.
        var everyone = (await RolesAsync()).Single(role => role.IsEveryone);
        await ExpectAsync(manager, client => client.PatchAsJsonAsync($"/api/v1/roles/{everyone.Id}", new { name = "all" }),
            HttpStatusCode.UnprocessableEntity, "everyone_role_fixed");

        // Deleting removes the assignment and keeps positions dense.
        await ExpectAsync(manager, client => client.DeleteAsync($"/api/v1/roles/{helper.Id}"), HttpStatusCode.NoContent);
        Assert.False(await App.WithDbAsync(db => db.MemberRoles.AnyAsync(item => item.RoleId == helper.Id)));

        var positions = (await RolesAsync()).Select(role => role.Position).OrderBy(position => position).ToList();
        Assert.Equal(Enumerable.Range(0, positions.Count), positions);
    }

    [Fact]
    public async Task Roles_can_be_reordered_and_reordering_changes_who_outranks_whom()
    {
        var first = await App.RoleAsync("first", new { kick_members = true });
        var second = await App.RoleAsync("second", new { kick_members = true });
        var a = await App.JoinAsync();
        var b = await App.JoinAsync();
        await App.AssignAsync(a.Id, first);
        await App.AssignAsync(b.Id, second);

        // "second" was created later, so it sits below "first": b cannot kick a.
        await ExpectAsync(b, client => client.DeleteAsync($"/api/v1/members/{a.Id}"), HttpStatusCode.Forbidden, "insufficient_rank");

        var firstPosition = (await RolesAsync()).Single(role => role.Id == first).Position;
        using var owner = App.Client(await App.OwnerTokenAsync());

        using (var moved = await owner.PatchAsJsonAsync($"/api/v1/roles/{second}", new { position = firstPosition }))
        {
            await TestApplication.ExpectAsync(moved, HttpStatusCode.OK);
        }

        var roles = await RolesAsync();
        Assert.True(roles.Single(role => role.Id == second).Position > roles.Single(role => role.Id == first).Position);

        await ExpectAsync(b, client => client.DeleteAsync($"/api/v1/members/{a.Id}"), HttpStatusCode.NoContent);
    }

    [Fact]
    public async Task Bans_end_membership_block_rejoining_and_can_be_lifted()
    {
        var banRole = await App.RoleAsync("banner", new { ban_members = true });
        var moderator = await App.JoinAsync();
        var member = await App.JoinAsync();
        await App.AssignAsync(moderator.Id, banRole);

        await ExpectAsync(member, client => client.PutAsJsonAsync($"/api/v1/bans/{moderator.Id}", new { reason = "no" }),
            HttpStatusCode.Forbidden, "missing_permission");

        await ExpectAsync(moderator, client => client.PutAsJsonAsync($"/api/v1/bans/{member.Id}", new { reason = "spam" }), HttpStatusCode.NoContent);
        await ExpectAsync(member, client => client.GetAsync("/api/v1/members/me"), HttpStatusCode.Unauthorized, "invalid_session");

        var bans = await SendAsync(moderator, client => client.GetAsync("/api/v1/bans"));
        var listed = (await bans.Content.ReadFromJsonAsync<List<BanResponse>>(TestApplication.JsonOptions))!;
        Assert.Contains(listed, ban => ban.MemberId == member.Id && ban.Reason == "spam" && ban.CreatedByMemberId == moderator.Id);

        // A banned identity cannot rejoin, even with an invite, and the invite stays unspent.
        var invite = await App.InviteAsync(uses: 1);

        using (var refused = await App.CreateSessionAsync(member.Issuer.Proof(member.Subject, await App.ChallengeAsync()), invite))
        {
            await TestApplication.ExpectAsync(refused, HttpStatusCode.Forbidden, "member_banned");
        }

        await ExpectAsync(moderator, client => client.DeleteAsync($"/api/v1/bans/{member.Id}"), HttpStatusCode.NoContent);

        using var rejoined = await App.CreateSessionAsync(member.Issuer.Proof(member.Subject, await App.ChallengeAsync()), invite);
        await TestApplication.ExpectAsync(rejoined, HttpStatusCode.Created);
    }

    [Fact]
    public async Task Members_see_each_other_and_their_own_permissions()
    {
        var invites = await App.RoleAsync("inviter", new { manage_invites = true });
        var kicks = await App.RoleAsync("kicker", new { kick_members = true });
        var member = await App.JoinAsync();
        await App.AssignAsync(member.Id, invites, kicks);

        var self = (await App.Client(member.Token).GetFromJsonAsync<SelfResponse>("/api/v1/members/me", TestApplication.JsonOptions))!;
        Assert.True(self.Permissions.ManageInvites && self.Permissions.KickMembers);
        Assert.False(self.Permissions.ManageGuild || self.Permissions.BanMembers);
        Assert.Equal([invites, kicks], self.Member.RoleIds);

        // Pages are ordered by ID and continue after the last one seen.
        using var client = App.Client(member.Token);
        var first = await client.GetFromJsonAsync<List<MemberResponse>>("/api/v1/members?limit=2", TestApplication.JsonOptions);
        var next = await client.GetFromJsonAsync<List<MemberResponse>>($"/api/v1/members?limit=2&after={first![1].Id}", TestApplication.JsonOptions);
        Assert.Equal(2, first.Count);
        Assert.True(next!.All(item => item.Id.CompareTo(first[1].Id) > 0));

        // Plain members cannot change guild settings; the owner can.
        await ExpectAsync(member, client => client.PatchAsJsonAsync("/api/v1/guild", new { name = "Renamed" }), HttpStatusCode.Forbidden, "missing_permission");

        using var owner = App.Client(await App.OwnerTokenAsync());
        using var renamed = await owner.PatchAsJsonAsync("/api/v1/guild", new { name = "Renamed" });
        await TestApplication.ExpectAsync(renamed, HttpStatusCode.OK);
        Assert.Equal("Renamed", (await client.GetFromJsonAsync<GuildResponse>("/api/v1/guild", TestApplication.JsonOptions))!.Name);
    }

    private static async Task JoinWithAsync(string invite, HttpStatusCode status, string? code = null)
    {
        var issuer = App.Issuers.Create();
        using var response = await App.CreateSessionAsync(issuer.Proof(Guid.NewGuid(), await App.ChallengeAsync()), invite);
        await TestApplication.ExpectAsync(response, status, code);
    }

    private static async Task<int> RemainingUsesAsync(HttpClient owner) =>
        (await owner.GetFromJsonAsync<List<InviteResponse>>("/api/v1/invites", TestApplication.JsonOptions))!
            .OrderByDescending(invite => invite.CreatedAt).First().RemainingUses;

    private static async Task SetModeAsync(HttpClient owner, string mode)
    {
        using var response = await owner.PatchAsJsonAsync("/api/v1/guild", new { membership_mode = mode });
        await TestApplication.ExpectAsync(response, HttpStatusCode.OK);
    }

    private static async Task<List<RoleResponse>> RolesAsync()
    {
        using var owner = App.Client(await App.OwnerTokenAsync());
        return (await owner.GetFromJsonAsync<List<RoleResponse>>("/api/v1/roles", TestApplication.JsonOptions))!;
    }

    private static async Task<HttpResponseMessage> SendAsync(TestApplication.TestMember member, Func<HttpClient, Task<HttpResponseMessage>> send)
    {
        using var client = App.Client(member.Token);
        return await send(client);
    }

    private static async Task ExpectAsync(
        TestApplication.TestMember member, Func<HttpClient, Task<HttpResponseMessage>> send, HttpStatusCode status, string? code = null)
    {
        using var response = await SendAsync(member, send);
        await TestApplication.ExpectAsync(response, status, code);
    }

    private static string Fake() => Binguschat.Guild.Services.Core.Secrets.Generate();
}
