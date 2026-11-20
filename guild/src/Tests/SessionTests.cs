// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Net;
using System.Net.Http.Json;
using Binguschat.Guild.Database.Models;
using Binguschat.Guild.Http.Authentication;
using Binguschat.Guild.Models.Responses;
using Microsoft.EntityFrameworkCore;
using Xunit;

namespace Binguschat.Guild.Tests;

public sealed class SessionTests
{
    private static TestApplication App => TestProgram.App;

    [Fact]
    public async Task Challenges_are_32_byte_secrets_that_expire_in_five_minutes()
    {
        using var client = App.Client();
        using var response = await client.PostAsync("/api/v1/auth/challenges", null);
        await TestApplication.ExpectAsync(response, HttpStatusCode.OK);

        var challenge = (await response.Content.ReadFromJsonAsync<ChallengeResponse>(TestApplication.JsonOptions))!;
        Assert.Matches("^[A-Za-z0-9_-]{43}$", challenge.Challenge);
        Assert.InRange(challenge.ExpiresAt - DateTimeOffset.UtcNow, TimeSpan.FromMinutes(4.9), TimeSpan.FromMinutes(5));
        Assert.Equal("no-store", response.Headers.CacheControl?.ToString());
    }

    [Fact]
    public async Task Provisioned_member_signs_in_and_their_profile_is_stored()
    {
        var issuer = App.Issuers.Create();
        var subject = Guid.NewGuid();
        var memberId = await App.AddMemberAsync(issuer, subject);

        long iat = DateTimeOffset.UtcNow.ToUnixTimeSeconds() - 10;
        var proof = issuer.Proof(subject, await App.ChallengeAsync(), generation: 3, profileVersion: 7, issuedAt: iat);

        using var response = await App.CreateSessionAsync(proof);
        await TestApplication.ExpectAsync(response, HttpStatusCode.Created);

        var session = (await response.Content.ReadFromJsonAsync<GuildSessionResponse>(TestApplication.JsonOptions))!;
        var verifiedAt = DateTimeOffset.FromUnixTimeSeconds(iat);
        Assert.Matches("^[A-Za-z0-9_-]{43}$", session.Token);
        Assert.Equal(memberId, session.MemberId);
        Assert.Equal(verifiedAt.AddDays(30), session.IdentityRevalidateAt);
        Assert.Equal(verifiedAt.AddDays(37), session.IdentityHardExpiresAt);
        Assert.False(session.RevalidationDue);

        var member = await App.WithDbAsync(db => db.Members.SingleAsync(item => item.Id == memberId));
        Assert.Equal(("active", "romulo", "Rômulo", 7L, 3L), (member.State, member.Username, member.DisplayName, member.ProfileVersion, member.SecurityGeneration));
        Assert.NotNull(member.JoinedAt);

        using var client = App.Client(session.Token);
        var sessions = await client.GetFromJsonAsync<List<SessionSummaryResponse>>("/api/v1/auth/sessions", TestApplication.JsonOptions);
        Assert.Equal(session.SessionId, Assert.Single(sessions!).SessionId);
        Assert.True(sessions![0].Current);
    }

    [Fact]
    public async Task Unknown_identity_is_rejected_without_using_up_the_challenge()
    {
        var issuer = App.Issuers.Create();
        var subject = Guid.NewGuid();
        var proof = issuer.Proof(subject, await App.ChallengeAsync());

        using var rejected = await App.CreateSessionAsync(proof);
        await TestApplication.ExpectAsync(rejected, HttpStatusCode.Forbidden, "membership_required");

        // The failed attempt rolled back, so the same proof works once the identity is a member.
        await App.AddMemberAsync(issuer, subject);
        using var accepted = await App.CreateSessionAsync(proof);
        await TestApplication.ExpectAsync(accepted, HttpStatusCode.Created);
    }

    [Fact]
    public async Task A_challenge_can_be_redeemed_only_once_even_concurrently()
    {
        var issuer = App.Issuers.Create();
        var subject = Guid.NewGuid();
        await App.AddMemberAsync(issuer, subject);
        var challenge = await App.ChallengeAsync();

        var proofs = Enumerable.Range(0, 4).Select(_ => issuer.Proof(subject, challenge)).ToArray();
        var responses = await Task.WhenAll(proofs.Select(proof => App.CreateSessionAsync(proof)));

        Assert.Equal(1, responses.Count(response => response.StatusCode == HttpStatusCode.Created));
        foreach (var response in responses.Where(response => response.StatusCode != HttpStatusCode.Created))
        {
            var body = await response.Content.ReadAsStringAsync();
            Assert.True(body.Contains("\"invalid_challenge\"") || body.Contains("\"service_busy\""), $"{(int)response.StatusCode}: {body}");
        }

        using var replay = await App.CreateSessionAsync(issuer.Proof(subject, challenge));
        await TestApplication.ExpectAsync(replay, HttpStatusCode.BadRequest, "invalid_challenge");

        foreach (var response in responses)
        {
            response.Dispose();
        }
    }

    [Fact]
    public async Task Security_generation_never_moves_backward_and_a_higher_one_revokes_sessions()
    {
        var issuer = App.Issuers.Create();
        var subject = Guid.NewGuid();
        await App.AddMemberAsync(issuer, subject);

        var first = await App.SignInAsync(issuer, subject, generation: 1);

        using var stale = await App.CreateSessionAsync(issuer.Proof(subject, await App.ChallengeAsync(), generation: 0));
        await TestApplication.ExpectAsync(stale, HttpStatusCode.Forbidden, "stale_security_generation");

        var second = await App.SignInAsync(issuer, subject, generation: 2);

        using var oldClient = App.Client(first.Token);
        using var revoked = await oldClient.GetAsync("/api/v1/auth/sessions");
        await TestApplication.ExpectAsync(revoked, HttpStatusCode.Unauthorized, "invalid_session");

        using var newClient = App.Client(second.Token);
        using var current = await newClient.GetAsync("/api/v1/auth/sessions");
        await TestApplication.ExpectAsync(current, HttpStatusCode.OK);
    }

    [Fact]
    public async Task Identity_deadlines_warn_then_block_and_revalidation_restores_access()
    {
        var issuer = App.Issuers.Create();
        var subject = Guid.NewGuid();
        await App.AddMemberAsync(issuer, subject);
        var session = await App.SignInAsync(issuer, subject);
        using var client = App.Client(session.Token);

        // Day 31: inside grace, allowed but flagged.
        await SetVerifiedAtAsync(session.SessionId, DateTimeOffset.UtcNow.AddDays(-31));
        using (var due = await client.GetAsync("/api/v1/auth/sessions"))
        {
            await TestApplication.ExpectAsync(due, HttpStatusCode.OK);
            Assert.Equal("true", due.Headers.GetValues(GuildSessionHandler.RevalidationHeader).Single());
        }

        // Day 38: past the hard deadline, ordinary access needs revalidation.
        await SetVerifiedAtAsync(session.SessionId, DateTimeOffset.UtcNow.AddDays(-38));
        using (var expired = await client.GetAsync("/api/v1/auth/sessions"))
        {
            await TestApplication.ExpectAsync(expired, HttpStatusCode.Unauthorized, "identity_revalidation_required");
        }

        long iat = DateTimeOffset.UtcNow.ToUnixTimeSeconds();
        using (var revalidated = await client.PostAsJsonAsync("/api/v1/auth/sessions/revalidate",
            new { proof = issuer.Proof(subject, await App.ChallengeAsync(), issuedAt: iat) }))
        {
            await TestApplication.ExpectAsync(revalidated, HttpStatusCode.OK);
            var body = (await revalidated.Content.ReadFromJsonAsync<GuildSessionResponse>(TestApplication.JsonOptions))!;
            Assert.Null(body.Token);
            Assert.Equal(DateTimeOffset.FromUnixTimeSeconds(iat).AddDays(30), body.IdentityRevalidateAt);
        }

        using (var restored = await client.GetAsync("/api/v1/auth/sessions"))
        {
            await TestApplication.ExpectAsync(restored, HttpStatusCode.OK);
        }

        // Day 45: beyond the seven-day recovery window, the session cannot be revalidated.
        await SetVerifiedAtAsync(session.SessionId, DateTimeOffset.UtcNow.AddDays(-45));
        using var lost = await client.PostAsJsonAsync("/api/v1/auth/sessions/revalidate",
            new { proof = issuer.Proof(subject, await App.ChallengeAsync()) });
        await TestApplication.ExpectAsync(lost, HttpStatusCode.Unauthorized, "invalid_session");
    }

    [Fact]
    public async Task Revalidation_requires_the_same_identity_and_replaces_the_session_on_a_higher_generation()
    {
        var issuer = App.Issuers.Create();
        var subject = Guid.NewGuid();
        var other = Guid.NewGuid();
        await App.AddMemberAsync(issuer, subject);
        await App.AddMemberAsync(issuer, other);
        var session = await App.SignInAsync(issuer, subject);
        using var client = App.Client(session.Token);

        using (var mismatch = await client.PostAsJsonAsync("/api/v1/auth/sessions/revalidate",
            new { proof = issuer.Proof(other, await App.ChallengeAsync()) }))
        {
            await TestApplication.ExpectAsync(mismatch, HttpStatusCode.Forbidden, "identity_mismatch");
        }

        using var replaced = await client.PostAsJsonAsync("/api/v1/auth/sessions/revalidate",
            new { proof = issuer.Proof(subject, await App.ChallengeAsync(), generation: 1) });
        await TestApplication.ExpectAsync(replaced, HttpStatusCode.OK);
        var replacement = (await replaced.Content.ReadFromJsonAsync<GuildSessionResponse>(TestApplication.JsonOptions))!;
        Assert.NotNull(replacement.Token);
        Assert.NotEqual(session.SessionId, replacement.SessionId);

        using var old = await client.GetAsync("/api/v1/auth/sessions");
        await TestApplication.ExpectAsync(old, HttpStatusCode.Unauthorized, "invalid_session");

        using var fresh = App.Client(replacement.Token);
        using var current = await fresh.GetAsync("/api/v1/auth/sessions");
        await TestApplication.ExpectAsync(current, HttpStatusCode.OK);
    }

    [Fact]
    public async Task Bans_block_existing_sessions_and_new_sign_ins()
    {
        var issuer = App.Issuers.Create();
        var subject = Guid.NewGuid();
        var memberId = await App.AddMemberAsync(issuer, subject);
        var session = await App.SignInAsync(issuer, subject);

        await App.WithDbAsync(async db =>
        {
            db.Bans.Add(new Ban { MemberId = memberId });
            await db.SaveChangesAsync();
        });

        using var client = App.Client(session.Token);
        using var existing = await client.GetAsync("/api/v1/auth/sessions");
        await TestApplication.ExpectAsync(existing, HttpStatusCode.Forbidden, "member_banned");

        using var fresh = await App.CreateSessionAsync(issuer.Proof(subject, await App.ChallengeAsync()));
        await TestApplication.ExpectAsync(fresh, HttpStatusCode.Forbidden, "member_banned");
    }

    [Fact]
    public async Task Members_renew_list_and_revoke_only_their_own_sessions()
    {
        var issuer = App.Issuers.Create();
        var subject = Guid.NewGuid();
        var stranger = Guid.NewGuid();
        await App.AddMemberAsync(issuer, subject);
        await App.AddMemberAsync(issuer, stranger);

        var phone = await App.SignInAsync(issuer, subject);
        var laptop = await App.SignInAsync(issuer, subject);
        var theirs = await App.SignInAsync(issuer, stranger);
        using var client = App.Client(phone.Token);

        await App.WithDbAsync(db => db.GuildSessions.Where(item => item.Id == phone.SessionId)
            .ExecuteUpdateAsync(setters => setters.SetProperty(item => item.IdleExpiresAt, DateTimeOffset.UtcNow.AddDays(1))));

        using (var renewed = await client.PostAsync("/api/v1/auth/sessions/renew", null))
        {
            await TestApplication.ExpectAsync(renewed, HttpStatusCode.OK);
            var body = (await renewed.Content.ReadFromJsonAsync<GuildSessionResponse>(TestApplication.JsonOptions))!;
            Assert.True(body.IdleExpiresAt > DateTimeOffset.UtcNow.AddDays(29));
        }

        var listed = await client.GetFromJsonAsync<List<SessionSummaryResponse>>("/api/v1/auth/sessions", TestApplication.JsonOptions);
        Assert.Equal([phone.SessionId, laptop.SessionId], listed!.Select(item => item.SessionId).ToArray());

        using (var notMine = await client.DeleteAsync($"/api/v1/auth/sessions/{theirs.SessionId}"))
        {
            await TestApplication.ExpectAsync(notMine, HttpStatusCode.NotFound, "session_not_found");
        }

        using (var revoked = await client.DeleteAsync($"/api/v1/auth/sessions/{laptop.SessionId}"))
        {
            await TestApplication.ExpectAsync(revoked, HttpStatusCode.NoContent);
        }

        using var laptopClient = App.Client(laptop.Token);
        using var gone = await laptopClient.GetAsync("/api/v1/auth/sessions");
        await TestApplication.ExpectAsync(gone, HttpStatusCode.Unauthorized, "invalid_session");

        using (var logout = await client.DeleteAsync($"/api/v1/auth/sessions/{phone.SessionId}"))
        {
            await TestApplication.ExpectAsync(logout, HttpStatusCode.NoContent);
        }

        using var after = await client.GetAsync("/api/v1/auth/sessions");
        await TestApplication.ExpectAsync(after, HttpStatusCode.Unauthorized, "invalid_session");
    }

    private static Task SetVerifiedAtAsync(Guid sessionId, DateTimeOffset verifiedAt) =>
        App.WithDbAsync(db => db.GuildSessions.Where(item => item.Id == sessionId)
            .ExecuteUpdateAsync(setters => setters.SetProperty(item => item.IdentityVerifiedAt, verifiedAt)));
}
