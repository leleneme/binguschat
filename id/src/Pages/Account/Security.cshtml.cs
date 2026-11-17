// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

using Binguschat.Id.Models.Requests;
using Binguschat.Id.Models.Responses;
using Binguschat.Id.Services.Domain;
using Binguschat.Id.Web;
using Microsoft.AspNetCore.Authentication;
using Microsoft.AspNetCore.Mvc;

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

    public string ActiveTab => RouteData.Values["tab"] as string ?? (Request.Query["handler"].ToString() switch
    {
        "Email" => "email",
        "Recovery" => "recovery",
        "LogoutAll" => "sessions",
        "Delete" => "delete",
        _ => "password"
    });

    public IActionResult OnGet(string? tab) =>
        tab is null or "password" or "email" or "recovery" or "sessions" or "delete" ? Page() : NotFound();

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
            ? "notice.email_change_sent"
            : "notice.email_change_failed");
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

    public async Task<IActionResult> OnPostDeleteAsync(CancellationToken cancellationToken)
    {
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
        return Done("notice.account_deleted", "/Index");
    }
}
