// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Id.Models.Requests;
using Binguschat.Id.Models.Responses;
using Binguschat.Id.Services.Domain;
using Binguschat.Id.Web;
using Microsoft.AspNetCore.Mvc;

namespace Binguschat.Id.Pages.Account;

public sealed class LogoutModel(SessionService sessions) : UiPageModel
{
    public IActionResult OnGet() => RedirectToPage("/Account/Index");

    public async Task<IActionResult> OnPostAsync(CancellationToken cancellationToken)
    {
        var result = await sessions.RevokeAsync(UserId, SessionId, SessionId, cancellationToken);

        if (!Succeeded(result))
        {
            return Page();
        }

        return await SignOutAsync();
    }
}
