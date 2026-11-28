// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Guild.Database;
using Binguschat.Guild.Database.Models;
using Binguschat.Guild.Http;
using Binguschat.Guild.Models;
using Binguschat.Guild.Models.Responses;
using Binguschat.Guild.Services.Core;
using Binguschat.Guild.Services.Events;
using Binguschat.Guild.Services.Voice;
using Microsoft.EntityFrameworkCore;

namespace Binguschat.Guild.Services.Domain;

public sealed class GuildSessionService(
    GuildDbContext db,
    AdmissionProofVerifier verifier,
    ChallengeService challenges,
    InviteService invites,
    GuildAdministration administration,
    EventLog events,
    SessionDeadlines deadlines,
    VoiceEnforcement voice)
{
    public static readonly ApiFailure InvalidChallenge = new(400, "invalid_challenge", "Challenge is unknown, already used or expired");
    public static readonly ApiFailure MembershipRequired = new(403, "membership_required", "This identity is not a member of the guild");
    public static readonly ApiFailure Banned = new(403, "member_banned", "This identity is banned from the guild");
    public static readonly ApiFailure StaleGeneration = new(403, "stale_security_generation", "This proof predates a newer sign-out on the ID server; get a new proof");
    public static readonly ApiFailure IdentityMismatch = new(403, "identity_mismatch", "The proof is for a different identity than this session");
    public static readonly ApiFailure InvalidSession = new(401, "invalid_session", "A valid guild session is required");
    public static readonly ApiFailure Busy = EventLog.Busy;

    /// <summary>
    /// Redeems a challenge and admission proof for a new session. Identities that are not current members
    /// join first, under the guild's membership mode; <paramref name="invite"/> is needed in invite_only mode.
    /// </summary>
    public async Task<Outcome<GuildSessionResponse>> CreateAsync(string proofText, string? invite, CancellationToken cancellationToken)
    {
        // Discovery and cryptography happen before the transaction opens.
        var verification = await verifier.VerifyAsync(proofText, cancellationToken);

        if (verification.Proof is not { } proof)
        {
            return Fail(verification.Failure!);
        }

        return await InTransactionAsync(async now =>
        {
            if (!await challenges.ConsumeAsync(proof.Challenge, now, cancellationToken))
            {
                return Fail(InvalidChallenge);
            }

            var members = db.Members.Where(member => member.Issuer == proof.Issuer && member.Subject == proof.Subject);
            var member = await LockAsync(members, cancellationToken) == 1 ? await members.SingleAsync(cancellationToken) : null;

            // Bans always win, before any invite is spent.
            if (member is not null && await db.Bans.AnyAsync(ban => ban.MemberId == member.Id, cancellationToken))
            {
                return Fail(Banned);
            }

            bool joining = member is null || member.State == MemberStates.Left;

            if (joining)
            {
                if (await JoinAsync(invite, now, cancellationToken) is { } refused)
                {
                    return Fail(refused);
                }

                member = await RecordJoinAsync(member, proof, now, cancellationToken);
            }

            if (await AdmitAsync(member!, proof, now, cancellationToken, joining) is { } failure)
            {
                return Fail(failure);
            }

            var (session, token) = NewSession(member!.Id, proof, now);
            db.GuildSessions.Add(session);
            await db.SaveChangesAsync(cancellationToken);

            return Success(deadlines.Describe(session, token, now));
        }, cancellationToken);
    }

    /// <summary>
    /// Applies a fresh proof to an owned session, resetting identity freshness. A higher security generation
    /// revokes every session of the member, so a replacement session and secret are returned instead.
    /// </summary>
    public async Task<Outcome<GuildSessionResponse>> RevalidateAsync(
        Guid memberId, Guid sessionId, string proofText, CancellationToken cancellationToken)
    {
        var verification = await verifier.VerifyAsync(proofText, cancellationToken);

        if (verification.Proof is not { } proof)
        {
            return Fail(verification.Failure!);
        }

        return await InTransactionAsync(async now =>
        {
            if (!await challenges.ConsumeAsync(proof.Challenge, now, cancellationToken))
            {
                return Fail(InvalidChallenge);
            }

            var members = db.Members.Where(member => member.Id == memberId && member.State == MemberStates.Active);

            if (await LockAsync(members, cancellationToken) == 0)
            {
                return Fail(InvalidSession);
            }

            var session = await db.GuildSessions.SingleOrDefaultAsync(item => item.Id == sessionId &&
                item.MemberId == memberId && item.RevokedAt == null && item.IdleExpiresAt > now, cancellationToken);

            if (session is null || now >= deadlines.RecoverableUntil(session.IdentityVerifiedAt))
            {
                return Fail(InvalidSession);
            }

            var member = await members.SingleAsync(cancellationToken);

            if (member.Issuer != proof.Issuer || member.Subject != proof.Subject)
            {
                return Fail(IdentityMismatch);
            }

            bool replace = proof.SecurityGeneration > member.SecurityGeneration;

            if (await AdmitAsync(member, proof, now, cancellationToken) is { } failure)
            {
                return Fail(failure);
            }

            if (replace)
            {
                var (replacement, token) = NewSession(member.Id, proof, now);
                db.GuildSessions.Add(replacement);
                await db.SaveChangesAsync(cancellationToken);

                return Success(deadlines.Describe(replacement, token, now));
            }

            // Freshness follows the signed issue time, and never moves backward.
            session.IdentityVerifiedAt = proof.IssuedAt > session.IdentityVerifiedAt ? proof.IssuedAt : session.IdentityVerifiedAt;
            session.LastActivityAt = now;
            session.IdleExpiresAt = now + SessionDeadlines.Idle;

            await db.GuildSessions.Where(item => item.Id == session.Id).ExecuteUpdateAsync(setters => setters
                .SetProperty(item => item.IdentityVerifiedAt, session.IdentityVerifiedAt)
                .SetProperty(item => item.LastActivityAt, now)
                .SetProperty(item => item.IdleExpiresAt, session.IdleExpiresAt), cancellationToken);

            return Success(deadlines.Describe(session, null, now));
        }, cancellationToken);
    }

    /// <summary>Extends inactivity. Identity freshness is unchanged; that needs revalidation.</summary>
    public async Task<Outcome<GuildSessionResponse>> RenewAsync(Guid sessionId, CancellationToken cancellationToken)
    {
        var now = DateTimeOffset.UtcNow;
        var idle = now + SessionDeadlines.Idle;
        var sessions = db.GuildSessions.Where(item => item.Id == sessionId && item.RevokedAt == null && item.IdleExpiresAt > now);

        int renewed = await sessions.ExecuteUpdateAsync(setters => setters
            .SetProperty(item => item.LastActivityAt, now)
            .SetProperty(item => item.IdleExpiresAt, idle), cancellationToken);

        if (renewed == 0)
        {
            return Fail(InvalidSession);
        }

        var session = await db.GuildSessions.SingleAsync(item => item.Id == sessionId, cancellationToken);
        return Success(deadlines.Describe(session, null, now));
    }

    public async Task<IReadOnlyList<SessionSummaryResponse>> ListAsync(
        Guid memberId, Guid currentSessionId, CancellationToken cancellationToken)
    {
        var now = DateTimeOffset.UtcNow;

        var sessions = await db.GuildSessions
            .Where(item => item.MemberId == memberId && item.RevokedAt == null && item.IdleExpiresAt > now)
            .OrderBy(item => item.CreatedAt).ThenBy(item => item.Id)
            .ToListAsync(cancellationToken);

        return sessions.Select(item => new SessionSummaryResponse(
            item.Id, item.CreatedAt, item.LastActivityAt, item.IdleExpiresAt,
            deadlines.RevalidateAt(item.IdentityVerifiedAt), deadlines.HardExpiresAt(item.IdentityVerifiedAt),
            item.Id == currentSessionId)).ToList();
    }

    /// <summary>Revokes one of the member's own sessions. Revoking the current session logs out.</summary>
    public async Task<bool> RevokeAsync(Guid memberId, Guid sessionId, CancellationToken cancellationToken)
    {
        var now = DateTimeOffset.UtcNow;

        int revoked = await db.GuildSessions
            .Where(item => item.Id == sessionId && item.MemberId == memberId && item.RevokedAt == null)
            .ExecuteUpdateAsync(setters => setters.SetProperty(item => item.RevokedAt, now), cancellationToken);

        if (revoked == 1)
        {
            voice.Recheck([memberId]);
        }

        return revoked == 1;
    }

    // Applies the membership mode. An invite is only spent when it is what admits the member.
    private async Task<ApiFailure?> JoinAsync(string? invite, DateTimeOffset now, CancellationToken cancellationToken)
    {
        var mode = await db.GuildSettings.Select(guild => guild.MembershipMode).SingleAsync(cancellationToken);

        return mode switch
        {
            MembershipModes.Open => null,
            MembershipModes.InviteOnly when invite is null => MembershipRequired,
            MembershipModes.InviteOnly => await invites.ConsumeAsync(invite, now, cancellationToken) ? null : InviteService.InvalidInvite,
            _ => MembershipRequired
        };
    }

    // Creates the member, or reactivates a former one. Earlier generation and profile versions are kept.
    private async Task<Member> RecordJoinAsync(Member? member, AdmissionProof proof, DateTimeOffset now, CancellationToken cancellationToken)
    {
        if (member is null)
        {
            member = new Member { Issuer = proof.Issuer, Subject = proof.Subject, CreatedAt = now };
            db.Members.Add(member);
            await db.SaveChangesAsync(cancellationToken);
        }

        member.JoinedAt = now;
        administration.Audit(member.Id, "member.join", now, targetMemberId: member.Id);

        return member;
    }

    // Checks ban and generation, then records the proof's generation and (if newer) profile on the member.
    private async Task<ApiFailure?> AdmitAsync(
        Member member, AdmissionProof proof, DateTimeOffset now, CancellationToken cancellationToken, bool joining = false)
    {
        if (await db.Bans.AnyAsync(ban => ban.MemberId == member.Id, cancellationToken))
        {
            return Banned;
        }

        if (proof.SecurityGeneration < member.SecurityGeneration)
        {
            return StaleGeneration;
        }

        if (proof.SecurityGeneration > member.SecurityGeneration)
        {
            await db.GuildSessions.Where(item => item.MemberId == member.Id && item.RevokedAt == null)
                .ExecuteUpdateAsync(setters => setters.SetProperty(item => item.RevokedAt, now), cancellationToken);
        }

        // A member provisioned locally has no profile yet; otherwise accept only newer profile versions.
        bool newer = proof.ProfileVersion > member.ProfileVersion || member.Username is null;

        // New members, including a provisioned owner's first sign-in, are announced once as joined;
        // existing members' profile changes as updated.
        if (joining || member.State == MemberStates.Pending)
        {
            await administration.EmitAsync(EventTypes.MemberJoined, now, cancellationToken, memberId: member.Id, resourceId: member.Id);
        }
        else if (newer && member.State == MemberStates.Active)
        {
            await administration.EmitAsync(EventTypes.MemberUpdated, now, cancellationToken, memberId: member.Id, resourceId: member.Id);
        }
        var profile = newer ? proof.Profile : new ProofProfile(member.Username!, member.DisplayName!, member.Bio ?? "", member.Avatar);
        long version = Math.Max(proof.ProfileVersion, member.ProfileVersion);
        var joinedAt = member.JoinedAt ?? now;

        await db.Members.Where(item => item.Id == member.Id).ExecuteUpdateAsync(setters => setters
            .SetProperty(item => item.State, MemberStates.Active)
            .SetProperty(item => item.JoinedAt, joinedAt)
            .SetProperty(item => item.SecurityGeneration, proof.SecurityGeneration)
            .SetProperty(item => item.ProfileVersion, version)
            .SetProperty(item => item.Username, profile.Username)
            .SetProperty(item => item.DisplayName, profile.DisplayName)
            .SetProperty(item => item.Bio, profile.Bio)
            .SetProperty(item => item.Avatar, profile.Avatar), cancellationToken);

        return null;
    }

    private static (GuildSession Session, string Token) NewSession(Guid memberId, AdmissionProof proof, DateTimeOffset now)
    {
        var token = Secrets.Generate();

        var session = new GuildSession
        {
            MemberId = memberId,
            SecretHash = Secrets.Hash(token),
            SecurityGeneration = proof.SecurityGeneration,
            CreatedAt = now,
            LastActivityAt = now,
            IdleExpiresAt = now + SessionDeadlines.Idle,
            IdentityVerifiedAt = proof.IssuedAt
        };

        return (session, token);
    }

    // Lock the member row first, matching the ordering used by every other member change.
    private static Task<int> LockAsync(IQueryable<Member> members, CancellationToken cancellationToken) =>
        members.ExecuteUpdateAsync(setters => setters.SetProperty(item => item.Version, Guid.NewGuid()), cancellationToken);

    private Task<Outcome<GuildSessionResponse>> InTransactionAsync(
        Func<DateTimeOffset, Task<Outcome<GuildSessionResponse>>> action, CancellationToken cancellationToken) =>
        events.RunAsync(action, cancellationToken);

    private static Outcome<GuildSessionResponse> Success(GuildSessionResponse session) => Outcome<GuildSessionResponse>.Success(session);

    private static Outcome<GuildSessionResponse> Fail(ApiFailure failure) => Outcome<GuildSessionResponse>.Fail(failure);
}
