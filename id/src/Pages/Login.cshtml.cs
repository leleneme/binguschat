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

namespace Binguschat.Id.Pages;

public sealed class LoginModel(LoginService login) : UiPageModel
{
    [BindProperty] public LoginRequest Input { get; set; } = new(null, null);

    public async Task<IActionResult> OnPostAsync(CancellationToken cancellationToken)
    {
        if (!await ValidateAsync(Input))
        {
            return Page();
        }

        var result = await login.LoginAsync(Input, cancellationToken);

        if (!Succeeded(result))
        {
            return Page();
        }

        if (!await BrowserSession.SignInAsync(HttpContext, result.Value!))
        {
            ModelState.AddModelError("", "This session was revoked during login. Please try again.");
            return Page();
        }

        return RedirectToPage("/Account/Index");
    }
}
