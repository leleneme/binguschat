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

public sealed class VerifyEmailModel(EmailVerificationService verification, VerificationResends resends) : UiPageModel
{
    [BindProperty] public EmailVerificationRequest Input { get; set; } = new(null, null);
    [BindProperty] public ResendVerificationRequest Resend { get; set; } = new(null);

    public async Task<IActionResult> OnPostAsync(CancellationToken cancellationToken)
    {
        if (!await ValidateAsync(Input))
        {
            return Page();
        }

        var result = await verification.ConfirmAsync(Input, cancellationToken);
        return Succeeded(result) ? Done("Email verified. You can now log in by email.", "/Login") : Page();
    }

    public async Task<IActionResult> OnPostResendAsync()
    {
        if (!await ValidateAsync(Resend, "Resend"))
        {
            return Page();
        }

        var prepared = await verification.PrepareAsync();

        if (prepared is null || !resends.TrySchedule(Resend.Email!.ToLowerInvariant(), prepared))
        {
            ModelState.AddModelError("", "Server is busy; try again shortly.");
            return Page();
        }

        return Done("If this address needs verification, check its inbox for a code.");
    }
}
