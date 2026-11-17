// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Id.Administration;
using Binguschat.Id.Configuration;
using Binguschat.Id.Database;
using Binguschat.Id.Database.Models;
using Binguschat.Id.Http;
using Binguschat.Id.Models.Requests;
using Binguschat.Id.Models.Responses;
using Binguschat.Id.Services.Core;
using Microsoft.AspNetCore.Mvc;
using Microsoft.EntityFrameworkCore;

namespace Binguschat.Id.Controllers;

[ApiController]
[Route("control")]
public sealed class AdminController(AppConfig config, IdDbContext db, AdminService admin, ILogger<AdminController> logger) : ControllerBase
{
    [HttpGet("status")]
    public ActionResult<AdminStatusResponse> Status() => new AdminStatusResponse(config.Issuer, config.Registration.Mode, DateTimeOffset.UtcNow);

    [HttpGet("users")]
    public async Task<ActionResult<List<AdminUserResponse>>> UsersAsync([FromQuery] Guid? after, CancellationToken cancellationToken) =>
        await db.Users.Where(user => after == null || user.Id.CompareTo(after.Value) > 0).OrderBy(user => user.Id).Take(100)
            .Select(user => new AdminUserResponse(user.Id, user.Username, user.State, user.CreatedAt)).ToListAsync(cancellationToken);

    [HttpGet("users/{id:guid}")]
    public async Task<ActionResult<AdminUserResponse>> UserAsync(Guid id, CancellationToken cancellationToken)
    {
        var user = await db.Users.Where(user => user.Id == id)
            .Select(user => new AdminUserResponse(user.Id, user.Username, user.State, user.CreatedAt)).SingleOrDefaultAsync(cancellationToken);
        return user is null ? NotFound() : Ok(user);
    }

    [HttpPost("users/{id:guid}/suspend")]
    public Task<IActionResult> SuspendAsync(Guid id, CancellationToken cancellationToken) => UpdateAsync(id, "suspended", cancellationToken);

    [HttpPost("users/{id:guid}/unsuspend")]
    public Task<IActionResult> UnsuspendAsync(Guid id, CancellationToken cancellationToken) => UpdateAsync(id, "active", cancellationToken);

    [HttpPost("users/{id:guid}/revoke-sessions")]
    public Task<IActionResult> RevokeAsync(Guid id, CancellationToken cancellationToken) => UpdateAsync(id, null, cancellationToken);

    private async Task<IActionResult> UpdateAsync(Guid id, string? state, CancellationToken cancellationToken)
    {
        var result = await admin.UpdateAccessAsync(id, state, cancellationToken);
        return result.Error is { } error ? ApiResults.Failure(HttpContext, error) : NoContent();
    }

    [HttpGet("invites")]
    public async Task<ActionResult<List<InviteResponse>>> InvitesAsync([FromQuery] Guid? after, CancellationToken cancellationToken) =>
        await db.Invites.Where(invite => after == null || invite.Id.CompareTo(after.Value) > 0).OrderBy(invite => invite.Id).Take(100)
            .Select(invite => new InviteResponse(invite.Id, invite.RemainingUses, invite.ExpiresAt, invite.RevokedAt)).ToListAsync(cancellationToken);

    [HttpPost("invites")]
    [ServiceFilter<ValidationFilter<CreateInviteRequest>>]
    public async Task<ActionResult<CreatedInviteResponse>> CreateInviteAsync(CreateInviteRequest request, CancellationToken cancellationToken)
    {
        var code = Secrets.Generate();
        var invite = new Invite { SecretHash = Secrets.Hash(code), RemainingUses = request.Uses, ExpiresAt = DateTimeOffset.UtcNow.AddDays(request.ExpiresInDays) };

        db.Invites.Add(invite);
        await db.SaveChangesAsync(cancellationToken);

        logger.LogInformation("Local operator created invite {InviteId}", invite.Id);
        return StatusCode(201, new CreatedInviteResponse(invite.Id, code, invite.RemainingUses, invite.ExpiresAt));
    }

    [HttpDelete("invites/{id:guid}")]
    public async Task<IActionResult> RevokeInviteAsync(Guid id, CancellationToken cancellationToken)
    {
        await db.Invites.Where(invite => invite.Id == id).ExecuteUpdateAsync(
            setters => setters.SetProperty(invite => invite.RevokedAt, DateTimeOffset.UtcNow), cancellationToken);

        logger.LogInformation("Local operator revoked invite {InviteId}", id);
        return NoContent();
    }
}
