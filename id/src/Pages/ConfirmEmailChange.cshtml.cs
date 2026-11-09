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

public sealed class ConfirmEmailChangeModel(AccountService accounts) : UiPageModel
{
    [BindProperty] public ConfirmEmailChangeRequest Input { get; set; } = new(null);
    public async Task<IActionResult> OnPostAsync(CancellationToken cancellationToken)
    {
        if (!await ValidateAsync(Input))
        {
            return Page();
        }

        var result = await accounts.ConfirmEmailChangeAsync(Input.Token!, cancellationToken);
        return Succeeded(result) ? Done("Your new email is verified and active.", "/Account/Index") : Page();
    }
}
