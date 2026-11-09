// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Id.Web;
using Binguschat.Id.Models.Requests;
using Binguschat.Id.Models.Responses;
using Binguschat.Id.Services.Domain;
using Microsoft.AspNetCore.Mvc;

namespace Binguschat.Id.Pages.Account;

public sealed class SessionsModel(SessionService sessions) : UiPageModel
{
    public List<SessionResponse> Sessions { get; private set; } = [];
    public async Task<IActionResult> OnGetAsync(CancellationToken cancellationToken)
    {
        var result = await sessions.ListAsync(UserId, SessionId, cancellationToken);

        if (!Succeeded(result))
        {
            return await SignOutAsync();
        }
        Sessions = result.Value!;
        return Page();
    }

    public async Task<IActionResult> OnPostRevokeAsync(Guid id, bool confirm, CancellationToken cancellationToken)
    {
        if (!confirm || id == Guid.Empty)
        {
            TempData["Message"] = "Select the confirmation checkbox to revoke a session.";
            return RedirectToPage();
        }

        var result = await sessions.RevokeAsync(UserId, SessionId, id, cancellationToken);

        if (!Succeeded(result))
        {
            return await OnGetAsync(cancellationToken);
        }

        return id == SessionId ? await SignOutAsync() : Done("Session revoked.");
    }
}
