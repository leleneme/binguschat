// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using System.Net.Http.Headers;
using System.Security.Claims;
using System.Text.Encodings.Web;
using Binguschat.Id.Database;
using Binguschat.Id.Services.Core;
using Microsoft.AspNetCore.Authentication;
using Microsoft.EntityFrameworkCore;
using Microsoft.Extensions.Options;

namespace Binguschat.Id.Http.Authentication;

public sealed class IdSessionHandler(
    IOptionsMonitor<AuthenticationSchemeOptions> options,
    ILoggerFactory logger,
    UrlEncoder encoder,
    IdDbContext db) : AuthenticationHandler<AuthenticationSchemeOptions>(options, logger, encoder)
{
    public const string SchemeName = "IdSession";
    public const string SessionIdClaim = "session_id";

    protected override async Task<AuthenticateResult> HandleAuthenticateAsync()
    {
        if (!AuthenticationHeaderValue.TryParse(Request.Headers.Authorization, out var header) ||
            !header.Scheme.Equals("Bearer", StringComparison.OrdinalIgnoreCase))
        {
            return AuthenticateResult.NoResult();
        }

        var token = header.Parameter;

        if (token is not { Length: 43 } || !token.All(character =>
            char.IsAsciiLetterOrDigit(character) || character is '-' or '_'))
        {
            return AuthenticateResult.Fail("Invalid session");
        }

        var hash = Secrets.Hash(token);
        var now = DateTimeOffset.UtcNow;

        var session = await db.IdSessions
            .Where(session => session.SecretHash.SequenceEqual(hash) && session.ExpiresAt > now)
            .Join(db.Users.Where(user => user.State == "active"),
                session => session.UserId,
                user => user.Id,
                (session, user) => new { session.Id, session.UserId })
            .SingleOrDefaultAsync(Context.RequestAborted);

        if (session is null)
        {
            return AuthenticateResult.Fail("Invalid session");
        }

        var identity = new ClaimsIdentity(
        [
            new Claim(ClaimTypes.NameIdentifier, session.UserId.ToString()),
            new Claim(SessionIdClaim, session.Id.ToString())
        ], SchemeName);

        return AuthenticateResult.Success(new AuthenticationTicket(new ClaimsPrincipal(identity), SchemeName));
    }

    protected override Task HandleChallengeAsync(AuthenticationProperties properties)
    {
        Response.Headers.WWWAuthenticate = "Bearer";
        return ApiResults.WriteFailureAsync(Context, new ApiFailure(401, "invalid_session", "A valid ID session is required"));
    }
}
