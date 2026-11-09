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

using Microsoft.AspNetCore.Authentication;

namespace Binguschat.Id.Pages.Account;

public sealed class SecurityModel(PasswordService passwords, AccountService accounts, SessionService sessions) : UiPageModel
{
    [BindProperty] public ChangePasswordRequest Password { get; set; } = new(null, null);
    [BindProperty] public ChangeEmailRequest Email { get; set; } = new(null, null);
    [BindProperty] public RegenerateRecoveryCodeRequest Recovery { get; set; } = new(null);
    [BindProperty] public LogoutAllRequest Logout { get; set; } = new(null);
    [BindProperty] public DeleteAccountRequest Delete { get; set; } = new(null);
    public string? RecoveryCode { get; private set; }
    public bool SessionRevoked { get; private set; }

    public async Task<IActionResult> OnPostPasswordAsync(CancellationToken cancellationToken)
    {
        if (!await ValidateAsync(Password, "Password"))
        {
            return Page();
        }

        var result = await passwords.ChangeAsync(UserId, SessionId, Password.CurrentPassword!, Password.NewPassword!, cancellationToken);

        if (Succeeded(result))
        {
            RecoveryCode = result.Value!.RecoveryCode;
            SessionRevoked = true;
            await HttpContext.SignOutAsync(BrowserSession.Scheme);
        }

        return Page();
    }

    public async Task<IActionResult> OnPostEmailAsync(CancellationToken cancellationToken)
    {
        if (!await ValidateAsync(Email, "Email"))
        {
            return Page();
        }

        var result = await accounts.ChangeEmailAsync(UserId, SessionId, Email.Email!, Email.Password!, cancellationToken);

        if (!Succeeded(result))
        {
            return Page();
        }

        return Done(result.Value!.VerificationEmailSent
            ? "A confirmation token was sent to the new address. Your current email stays active until confirmation."
            : "The change is pending, but email submission failed. Request the change again to send a new token.");
    }

    public async Task<IActionResult> OnPostRecoveryAsync(CancellationToken cancellationToken)
    {
        if (!await ValidateAsync(Recovery, "Recovery"))
        {
            return Page();
        }

        var result = await passwords.RegenerateAsync(UserId, SessionId, Recovery.Password!, cancellationToken);

        if (Succeeded(result))
        {
            RecoveryCode = result.Value!.RecoveryCode;
        }

        return Page();
    }

    public async Task<IActionResult> OnPostLogoutAllAsync(CancellationToken cancellationToken)
    {
        if (!await ValidateAsync(Logout, "Logout"))
        {
            return Page();
        }

        var result = await sessions.LogoutAllAsync(UserId, SessionId, Logout.Password!, cancellationToken);
        return Succeeded(result) ? await SignOutAsync() : Page();
    }

    public async Task<IActionResult> OnPostDeleteAsync(bool confirmDelete, CancellationToken cancellationToken)
    {
        if (!confirmDelete)
        {
            ModelState.AddModelError("", "Confirm that you want to delete your account.");
        }

        if (!await ValidateAsync(Delete, "Delete"))
        {
            return Page();
        }

        var result = await accounts.DeleteAsync(UserId, SessionId, Delete.Password!, cancellationToken);

        if (!Succeeded(result))
        {
            return Page();
        }
        await HttpContext.SignOutAsync(BrowserSession.Scheme);
        return Done("Your account has been deleted.", "/Index");
    }
}
