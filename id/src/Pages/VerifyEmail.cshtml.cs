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

public sealed class VerifyEmailModel(EmailVerificationService verification, VerificationResends resends, AppConfig config) : UiPageModel
{
    [BindProperty] public EmailVerificationRequest Input { get; set; } = new(null, null);
    [BindProperty] public ResendVerificationRequest Resend { get; set; } = new(null);

    public void OnGet()
    {
        var email = TempData.Peek("VerificationEmail") as string;
        Input = new(email, null);
        Resend = new(email);
    }

    public async Task<IActionResult> OnPostAsync(CancellationToken cancellationToken)
    {
        Resend = new(Input.Email);

        if (!await ValidateAsync(Input))
        {
            return Page();
        }

        var result = await verification.ConfirmAsync(Input, cancellationToken);
        if (!Succeeded(result))
        {
            return Page();
        }

        TempData.Remove("VerificationEmail");
        return Done("notice.email_verified", "/Login");
    }

    public async Task<IActionResult> OnPostResendAsync()
    {
        Input = new(Resend.Email, null);

        if (!await ValidateAsync(Resend, "Resend"))
        {
            return Page();
        }

        if (!config.Smtp.Enabled)
        {
            ModelState.AddModelError("", "email_unavailable");
            return Page();
        }

        var prepared = await verification.PrepareAsync();

        if (prepared is null || !resends.TrySchedule(Resend.Email!.ToLowerInvariant(), prepared))
        {
            ModelState.AddModelError("", "service_busy");
            return Page();
        }

        TempData["VerificationEmail"] = Resend.Email;
        return Done("notice.verification_requested");
    }
}
