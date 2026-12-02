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

public sealed class ResetPasswordModel(PasswordResetRequests requests, PasswordService passwords, AppConfig config) : UiPageModel
{
    [BindProperty] public PasswordResetRequest RequestInput { get; set; } = new(null);
    [BindProperty] public ConfirmPasswordResetRequest Input { get; set; } = new(null, null);
    public string? RecoveryCode { get; private set; }

    public async Task<IActionResult> OnPostRequestAsync()
    {
        if (!await ValidateAsync(RequestInput, "RequestInput"))
        {
            return Page();
        }

        if (!config.Smtp.Enabled)
        {
            ModelState.AddModelError("", "email_unavailable");
            return Page();
        }

        if (!requests.TrySchedule(RequestInput.Login!.ToLowerInvariant()))
        {
            ModelState.AddModelError("", "service_busy");
            return Page();
        }

        return Done("notice.reset_requested");
    }

    public async Task<IActionResult> OnPostAsync(CancellationToken cancellationToken)
    {
        if (!await ValidateAsync(Input))
        {
            return Page();
        }

        var result = await passwords.RecoverAsync(null, Input.Token!, Input.NewPassword!, cancellationToken);

        if (Succeeded(result))
        {
            RecoveryCode = result.Value!.RecoveryCode;
        }

        return Page();
    }
}
