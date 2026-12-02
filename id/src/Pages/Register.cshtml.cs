// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Id.Configuration;
using Binguschat.Id.Models.Requests;
using Binguschat.Id.Models.Responses;
using Binguschat.Id.Services.Domain;
using Binguschat.Id.Web;
using Microsoft.AspNetCore.Mvc;

namespace Binguschat.Id.Pages;

public sealed class RegisterModel(RegistrationService registration, AppConfig config) : UiPageModel
{
    [BindProperty] public RegistrationRequest Input { get; set; } = new(null, null, null, null);
    public RegistrationResponse? Registered { get; private set; }
    public bool InviteRequired => config.Registration.Mode == "invite_only";
    public bool EmailEnabled => config.Smtp.Enabled;

    public async Task<IActionResult> OnPostAsync(CancellationToken cancellationToken)
    {
        if (!await ValidateAsync(Input))
        {
            return Page();
        }

        var result = await registration.RegisterAsync(Input, cancellationToken);

        if (Succeeded(result))
        {
            Registered = result.Value;

            if (Input.Email is not null)
            {
                TempData["VerificationEmail"] = Input.Email;
            }
        }

        return Page();
    }
}
