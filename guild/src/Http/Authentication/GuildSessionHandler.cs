// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Net.Http.Headers;
using System.Security.Claims;
using System.Text.Encodings.Web;
using Binguschat.Guild.Database;
using Binguschat.Guild.Models;
using Binguschat.Guild.Services.Core;
using Binguschat.Guild.Services.Domain;
using Microsoft.AspNetCore.Authentication;
using Microsoft.EntityFrameworkCore;
using Microsoft.Extensions.Options;

namespace Binguschat.Guild.Http.Authentication;

/// <summary>Lets an endpoint accept a session past its identity hard deadline, within the recovery window.</summary>
[AttributeUsage(AttributeTargets.Method)]
public sealed class AllowIdentityRecoveryAttribute : Attribute;

/// <summary>
/// Authenticates guild session bearer tokens entirely from local state: session, member, ban,
/// issuer trust and identity deadlines. No ID server request is made.
/// </summary>
public sealed class GuildSessionHandler(
    IOptionsMonitor<AuthenticationSchemeOptions> options,
    ILoggerFactory logger,
    UrlEncoder encoder,
    GuildDbContext db,
    IssuerPolicy policy,
    SessionDeadlines deadlines) : AuthenticationHandler<AuthenticationSchemeOptions>(options, logger, encoder)
{
    public const string SchemeName = "GuildSession";
    public const string SessionIdClaim = "session_id";
    public const string RevalidationHeader = "Binguschat-Revalidation-Due";

    private static readonly object FailureKey = new();
    private static readonly ApiFailure RevalidationRequired =
        new(401, "identity_revalidation_required", "Identity must be revalidated with a fresh admission proof");
    private static readonly ApiFailure Untrusted = new(403, "issuer_not_trusted", "This guild no longer accepts identities from that issuer");

    protected override async Task<AuthenticateResult> HandleAuthenticateAsync()
    {
        if (!AuthenticationHeaderValue.TryParse(Request.Headers.Authorization, out var header) ||
            !header.Scheme.Equals("Bearer", StringComparison.OrdinalIgnoreCase))
        {
            return AuthenticateResult.NoResult();
        }

        if (!InputRules.IsSecret(header.Parameter))
        {
            return Reject(GuildSessionService.InvalidSession);
        }

        var hash = Secrets.Hash(header.Parameter!);
        var now = DateTimeOffset.UtcNow;

        var found = await db.GuildSessions
            .Where(session => session.SecretHash == hash && session.RevokedAt == null && session.IdleExpiresAt > now)
            .Join(db.Members, session => session.MemberId, member => member.Id, (session, member) => new
            {
                session.Id,
                session.MemberId,
                session.IdentityVerifiedAt,
                session.LastActivityAt,
                session.SecurityGeneration,
                MemberGeneration = member.SecurityGeneration,
                member.State,
                member.Issuer,
                Banned = db.Bans.Any(ban => ban.MemberId == member.Id)
            })
            .SingleOrDefaultAsync(Context.RequestAborted);

        if (found is null || found.State != MemberStates.Active || found.SecurityGeneration != found.MemberGeneration)
        {
            return Reject(GuildSessionService.InvalidSession);
        }

        // Bans and issuer trust apply to existing sessions immediately, not only at sign-in.
        if (found.Banned)
        {
            return Reject(GuildSessionService.Banned);
        }

        if (!policy.IsTrusted(found.Issuer))
        {
            return Reject(Untrusted);
        }

        bool recovery = Context.GetEndpoint()?.Metadata.GetMetadata<AllowIdentityRecoveryAttribute>() is not null;

        if (now >= deadlines.HardExpiresAt(found.IdentityVerifiedAt))
        {
            if (!recovery)
            {
                return Reject(RevalidationRequired);
            }

            if (now >= deadlines.RecoverableUntil(found.IdentityVerifiedAt))
            {
                return Reject(GuildSessionService.InvalidSession);
            }
        }
        else if (!recovery && now - found.LastActivityAt >= SessionDeadlines.ActivityResolution)
        {
            // Ordinary use renews inactivity, at most once per resolution interval.
            var idle = now + SessionDeadlines.Idle;

            await db.GuildSessions.Where(session => session.Id == found.Id && session.RevokedAt == null)
                .ExecuteUpdateAsync(setters => setters
                    .SetProperty(session => session.LastActivityAt, now)
                    .SetProperty(session => session.IdleExpiresAt, idle), Context.RequestAborted);
        }

        if (now >= deadlines.RevalidateAt(found.IdentityVerifiedAt))
        {
            Response.Headers[RevalidationHeader] = "true";
        }

        var identity = new ClaimsIdentity(
        [
            new Claim(ClaimTypes.NameIdentifier, found.MemberId.ToString()),
            new Claim(SessionIdClaim, found.Id.ToString())
        ], SchemeName);

        return AuthenticateResult.Success(new AuthenticationTicket(new ClaimsPrincipal(identity), SchemeName));
    }

    protected override Task HandleChallengeAsync(AuthenticationProperties properties)
    {
        var failure = Context.Items[FailureKey] as ApiFailure ?? GuildSessionService.InvalidSession;

        if (failure.Status == 401)
        {
            Response.Headers.WWWAuthenticate = "Bearer";
        }

        return ApiResults.WriteFailureAsync(Context, failure);
    }

    private AuthenticateResult Reject(ApiFailure failure)
    {
        Context.Items[FailureKey] = failure;
        return AuthenticateResult.Fail(failure.Code);
    }
}
