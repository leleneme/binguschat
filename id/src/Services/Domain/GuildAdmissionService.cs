// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Id.Configuration;
using Binguschat.Id.Models;
using Binguschat.Id.Models.Requests;
using Binguschat.Id.Models.Responses;
using Binguschat.Id.Services.Core;

namespace Binguschat.Id.Services.Domain;

public sealed class GuildAdmissionService(AppConfig config, SessionService sessions, SigningKeys keys)
{
    public Task<Outcome<GuildAdmissionResponse>> IssueAsync(
        Guid userId, Guid sessionId, GuildAdmissionRequest request, CancellationToken cancellationToken) =>
        sessions.WithSessionAsync(userId, sessionId, (user, now) =>
        {
            if (!user.EmailVerified || user.ActivationPending)
            {
                return Task.FromResult(Outcome<GuildAdmissionResponse>.Fail(ServiceError.EmailVerificationRequired));
            }

            var policy = config.GuildAdmission;
            if (!policy.Enabled || policy.BlockedGuilds.Contains(request.Guild!, StringComparer.Ordinal) ||
                (policy.Mode == "allowlist" && !policy.AllowedGuilds.Contains(request.Guild!, StringComparer.Ordinal)))
            {
                return Task.FromResult(Outcome<GuildAdmissionResponse>.Fail(ServiceError.GuildDestinationDenied));
            }

            var profile = new GuildProfileResponse(
                user.Username!, user.DisplayName!, user.Bio,
                user.AvatarBlob is null ? null : $"{config.Issuer}/avatars/{Path.GetFileName(user.AvatarBlob)}");

            long issuedAt = now.ToUnixTimeSeconds();
            var claims = new GuildAdmissionClaims(
                config.Issuer, user.Id.ToString(), request.Guild!, request.Challenge!,
                Secrets.Generate(), issuedAt, issuedAt + 300,
                user.SecurityGeneration, user.ProfileVersion, profile);

            var proof = keys.SignAdmission(claims);
            return Task.FromResult(Outcome<GuildAdmissionResponse>.Success(new GuildAdmissionResponse(proof)));
        }, cancellationToken, write: false);
}
