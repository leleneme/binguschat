// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Guild.Database;
using Binguschat.Guild.Database.Models;
using Binguschat.Guild.Http;
using Binguschat.Guild.Models;
using Binguschat.Guild.Models.Requests;
using Binguschat.Guild.Models.Responses;
using Binguschat.Guild.Services.Core;
using Microsoft.EntityFrameworkCore;

namespace Binguschat.Guild.Services.Domain;

public sealed class InviteService(GuildDbContext db, GuildAdministration administration)
{
    public const int MaxActive = 1000;
    public const int DefaultUses = 1;
    public static readonly TimeSpan DefaultLifetime = TimeSpan.FromDays(7);

    public static readonly ApiFailure InvalidInvite = new(400, "invalid_invite", "Invite is unknown, revoked, used up or expired");
    public static readonly ApiFailure NotFound = new(404, "invite_not_found", "Invite not found");
    public static readonly ApiFailure TooMany = new(409, "too_many_invites", "Too many active invites; revoke some first");

    public Task<Outcome<CreatedInviteResponse>> CreateAsync(Guid actorId, CreateInviteRequest request, CancellationToken cancellationToken) =>
        administration.RunAsync<CreatedInviteResponse>(actorId, async (actor, now) =>
        {
            if (!actor.Permissions.ManageInvites)
            {
                return Outcome<CreatedInviteResponse>.Fail(GuildAdministration.MissingPermission);
            }

            if (await Active(now).CountAsync(cancellationToken) >= MaxActive)
            {
                return Outcome<CreatedInviteResponse>.Fail(TooMany);
            }

            var secret = Secrets.Generate();
            var lifetime = request.ExpiresInSeconds is { } seconds ? TimeSpan.FromSeconds(seconds) : DefaultLifetime;

            var invite = new Invite
            {
                SecretHash = Secrets.Hash(secret),
                CreatedByMemberId = actor.MemberId,
                RemainingUses = request.MaxUses ?? DefaultUses,
                CreatedAt = now,
                ExpiresAt = now + lifetime
            };

            db.Invites.Add(invite);
            administration.Audit(actor.MemberId, "invite.create", now);

            return Outcome<CreatedInviteResponse>.Success(new CreatedInviteResponse(secret, invite.Id, invite.RemainingUses, invite.ExpiresAt));
        }, cancellationToken);

    public async Task<Outcome<IReadOnlyList<InviteResponse>>> ListAsync(Guid actorId, CancellationToken cancellationToken)
    {
        var actor = await administration.LoadActorAsync(actorId, cancellationToken);

        if (actor is not { Permissions.ManageInvites: true })
        {
            return Outcome<IReadOnlyList<InviteResponse>>.Fail(GuildAdministration.MissingPermission);
        }

        var invites = await Active(DateTimeOffset.UtcNow)
            .OrderBy(invite => invite.CreatedAt).ThenBy(invite => invite.Id)
            .Select(invite => new InviteResponse(invite.Id, invite.CreatedByMemberId, invite.RemainingUses, invite.CreatedAt, invite.ExpiresAt))
            .ToListAsync(cancellationToken);

        return Outcome<IReadOnlyList<InviteResponse>>.Success(invites);
    }

    public Task<Outcome<bool>> RevokeAsync(Guid actorId, Guid inviteId, CancellationToken cancellationToken) =>
        administration.RunAsync<bool>(actorId, async (actor, now) =>
        {
            if (!actor.Permissions.ManageInvites)
            {
                return Outcome<bool>.Fail(GuildAdministration.MissingPermission);
            }

            int revoked = await db.Invites.Where(invite => invite.Id == inviteId && invite.RevokedAt == null)
                .ExecuteUpdateAsync(setters => setters.SetProperty(invite => invite.RevokedAt, now), cancellationToken);

            if (revoked == 0)
            {
                return Outcome<bool>.Fail(NotFound);
            }

            administration.Audit(actor.MemberId, "invite.revoke", now);
            return Outcome<bool>.Success(true);
        }, cancellationToken);

    /// <summary>Uses one invite use inside the caller's transaction. False if the invite is not usable.</summary>
    public async Task<bool> ConsumeAsync(string secret, DateTimeOffset now, CancellationToken cancellationToken)
    {
        var hash = Secrets.Hash(secret);

        int consumed = await Active(now).Where(invite => invite.SecretHash == hash)
            .ExecuteUpdateAsync(setters => setters.SetProperty(invite => invite.RemainingUses, invite => invite.RemainingUses - 1), cancellationToken);

        return consumed == 1;
    }

    private IQueryable<Invite> Active(DateTimeOffset now) => db.Invites.Where(invite =>
        invite.RevokedAt == null && invite.RemainingUses > 0 && invite.ExpiresAt > now);
}
