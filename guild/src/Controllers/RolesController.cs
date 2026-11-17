// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Guild.Http;
using Binguschat.Guild.Models.Requests;
using Binguschat.Guild.Models.Responses;
using Binguschat.Guild.Services.Domain;
using Microsoft.AspNetCore.Mvc;

namespace Binguschat.Guild.Controllers;

[Route("api/v1/roles")]
public sealed class RolesController(RoleService roles) : MemberControllerBase
{
    /// <summary>All roles, highest first. The everyone role is last, at position 0.</summary>
    [HttpGet]
    public Task<IReadOnlyList<RoleResponse>> ListAsync(CancellationToken cancellationToken) => roles.ListAsync(cancellationToken);

    /// <summary>Creates a role just above everyone. Requires manage_roles and only grants permissions you have.</summary>
    [HttpPost]
    [ServiceFilter<ValidationFilter<CreateRoleRequest>>]
    [ProducesResponseType<RoleResponse>(StatusCodes.Status200OK)]
    public async Task<IActionResult> CreateAsync(CreateRoleRequest request, CancellationToken cancellationToken) =>
        Respond(await roles.CreateAsync(MemberId, request, cancellationToken));

    /// <summary>Renames, recolors, moves or changes permissions of a role below your highest role.</summary>
    [HttpPatch("{id:guid}")]
    [ServiceFilter<ValidationFilter<UpdateRoleRequest>>]
    [ProducesResponseType<RoleResponse>(StatusCodes.Status200OK)]
    public async Task<IActionResult> UpdateAsync(Guid id, UpdateRoleRequest request, CancellationToken cancellationToken) =>
        Respond(await roles.UpdateAsync(MemberId, id, request, cancellationToken));

    [HttpDelete("{id:guid}")]
    public async Task<IActionResult> DeleteAsync(Guid id, CancellationToken cancellationToken) =>
        RespondNoContent(await roles.DeleteAsync(MemberId, id, cancellationToken));
}
